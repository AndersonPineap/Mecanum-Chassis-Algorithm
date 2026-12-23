"""Check generated pin config and the *linked* Cortex-M image. Run on every build."""
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
def read(name):
    return (root / name).read_text(encoding="utf-8")

def require(ok, why):
    if not ok:
        raise SystemExit("DriverBoard safety audit failed: " + why)

def invoke(tool, *args):
    return subprocess.check_output(["arm-none-eabi-" + tool, *args], text=True, encoding="utf-8",
                                   errors="replace")

def check_clock(ioc, main):
    # HSE_VALUE is unused metadata. Do not allow CubeMX to assign the oscillator pins.
    require(not any(k.startswith(("PH0-OSC_IN.", "PH1-OSC_OUT.")) or
                    v in ("PH0-OSC_IN", "PH1-OSC_OUT") for k, v in ioc.items()), "HSE pins")
    for key, value in {
        "HSI_VALUE": "16000000", "PLLSourceVirtual": "RCC_PLLSOURCE_HSI",
        "PLLM": "16", "PLLN": "336", "PLLQ": "7", "SYSCLKSource": "RCC_SYSCLKSOURCE_PLLCLK",
        "SYSCLKFreq_VALUE": "168000000", "APB1Freq_Value": "42000000",
        "APB2Freq_Value": "84000000", "PLLQCLKFreq_Value": "48000000",
    }.items():
        require(ioc.get("RCC." + key) == value, "CubeMX RCC." + key)
    for field, value in {
        "OscillatorType": "RCC_OSCILLATORTYPE_HSI", "HSIState": "RCC_HSI_ON",
        "HSICalibrationValue": "RCC_HSICALIBRATION_DEFAULT", "PLL.PLLState": "RCC_PLL_ON",
        "PLL.PLLSource": "RCC_PLLSOURCE_HSI", "PLL.PLLM": "16", "PLL.PLLN": "336",
        "PLL.PLLP": "RCC_PLLP_DIV2", "PLL.PLLQ": "7", "SYSCLKSource": "RCC_SYSCLKSOURCE_PLLCLK",
        "AHBCLKDivider": "RCC_SYSCLK_DIV1", "APB1CLKDivider": "RCC_HCLK_DIV4",
        "APB2CLKDivider": "RCC_HCLK_DIV2",
    }.items():
        values = re.findall(r"\." + re.escape(field) + r"\s*=\s*([^;]+);", main)
        require(values == [value], "SystemClock_Config " + field)
    require(not re.search(r"RCC_\w*HSE|HAL_RCC_EnableCSS", main), "HSE-dependent startup")

def audit(elf):
    ioc = dict(s.split("=", 1) for s in read("STM32.ioc").splitlines() if "=" in s)
    expected = {
        "PA12": "GPIO_Output", "PA13": "SYS_JTMS-SWDIO", "PA14": "SYS_JTCK-SWCLK",
        "PD8": "USART3_TX", "PD9": "USART3_RX", "PA2": "USART2_TX", "PA3": "USART2_RX",
        "PC10": "UART4_TX", "PC11": "UART4_RX", "PA6": "GPIO_Output", "PC12": "GPIO_Input",
        "PB12": "GPIO_Output", "PE5": "GPIO_Input",
    }
    for i in range(4):
        expected[f"PA{i+8}"]=f"S_TIM1_CH{i+1}"
    for i in range(3):
        expected[f"PC{i+6}"]=f"S_TIM8_CH{i+1}"
    require(ioc.get("TIM8.Prescaler")=="167" and ioc.get("TIM8.Period")=="19999",
            "TIM8 servo time base")
    for i in range(8):
        expected[f"PD{i}"]="GPIO_Output"
    for i, pair in enumerate([("PA15","PB3"), ("PB4","PB5"), ("PB6","PB7"), ("PA0-WKUP","PA1")], 2):
        expected[pair[0]]=f"S_TIM{i}_CH1" + ("_ETR" if i==2 else "")
        expected[pair[1]]=f"S_TIM{i}_CH2"
        require(ioc[f"TIM{i}.EncoderMode"]=="TIM_ENCODERMODE_TI12", "quadrature")
    for pin, signal in expected.items():
        require(ioc.get(pin + ".Signal") == signal, pin + " " + signal)
    require(ioc["PA12.GPIO_Label"] == "STBY", "STBY net")
    hdr = read("Core/Inc/main.h")
    for name, pin in {"STBY":"A12", "PAGE":"C12", "RGB":"A6", "BEEP":"B12","BT_STATE":"E5"}.items():
        require(re.search(rf"#define\s+{name}_Pin\s+GPIO_PIN_{pin[1:]}\b", hdr)
                and re.search(rf"#define\s+{name}_GPIO_Port\s+GPIO{pin[0]}\b", hdr), name)
    gpio = read("Core/Src/gpio.c")
    require(re.search(r"HAL_GPIO_WritePin\(GPIOA,[^;]*STBY_Pin[^;]*GPIO_PIN_RESET",gpio),
            "preload PA12 low")
    uart = read("Core/Src/usart.c")
    require(re.search(r"GPIO_PIN_8\s*\|\s*GPIO_PIN_9;[^{}]*GPIO_AF7_USART3;[^{}]*HAL_GPIO_Init\(GPIOD",uart),
            "CH340C must use PD8/PD9")
    tim = read("Core/Src/tim.c")
    require("htim8.Init.Prescaler = 167;" in tim and "htim8.Init.Period = 19999;" in tim
            and tim.count("HAL_TIM_PWM_ConfigChannel(&htim8,")==3
            and tim.count("sConfigOC.Pulse = 0;")==2, "TIM8 PWM or startup pulse")
    for src in ("output.cpp", "watch.cpp", "commit.cpp", "bench.cpp", "serial_port.cpp",
                "link.cpp", "control.cpp", "session.cpp", "oled.cpp", "imu_step.cpp", "i2c_bus.cpp"):
        require("pressed(" not in read("App/"+src), "SW2 must be display-only")
    board=read("App/platform.cpp")
    require(board.count("pressed()")==2 and "#ifdef DRIVERBOARD_PULSE\nbool pulseButton() { return pressed(); }\n#endif" in board
            and "#ifdef DRIVERBOARD_PULSE\n    return;\n#else\n    const bool key=pressed();" in board, "SW2 profile separation")
    require(tim.count("IC1Filter = 6;")==4 and tim.count("IC2Filter = 6;")==4
            and "htim1.Init.Period = 8399;" in tim and "TIM_AUTOMATICOUTPUT_ENABLE" not in tim,
            "encoder filter, PWM period or automatic bridge enable")
    for folder in ("App", "Core/Src", "Core/Inc"):
        for path in (root / folder).rglob("*"):
            if path.suffix not in (".c", ".cpp", ".h", ".hpp"): continue
            src = path.read_text(encoding="utf-8")
            bad = re.search(r"__WF[IE]\b|FLASH\s*->\s*(?:OPT|KEY|CR)|HAL_FLASH\w*_(?:Unlock|Program|Erase|OB)"
                            r"|SCB_SCR_SLEEP|GPIO_PIN_(?:13|14)\b|HAL_TIM_PWM_Start|HAL_PWR_Enter"
                            r"|0x(?:45670123|cdef89ab|08192a3b|4c5d6e7f)\b", src, re.I)
            require(not bad, str(path) + " " + (bad[0] if bad else ""))
    main = read("Core/Src/main.c")
    check_clock(ioc, main)
    require(main.index("DriverBoard_EarlySafe();") < main.index("HAL_Init();") < main.index("SystemClock_Config();")
            < main.index("DriverBoard_Init();") < main.index("DriverBoard_Poll();"), "startup order")
    dis = invoke("objdump", "-d", elf)
    symbols = invoke("nm", "--defined-only", elf)
    require("HAL_RCC_EnableCSS" not in symbols, "HSE CSS linked")
    require(not re.search(r"\bwf[ie](?:eq|ne|cs|cc|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)?(?:\.\w+)?\b", dis, re.I), "wait instruction linked")
    require(not re.search(r"HAL_FLASH\w*_(?:Unlock|Program|Erase|OB)|HAL_PWR\w*_Enter|HAL_SuspendTick",symbols),
            "flash mutation, sleep or suspended tick linked")
    for sym in ("DriverBoard_Fatal","DriverBoard_Init","DriverBoard_Poll","DriverBoard_EarlySafe","TIM7_IRQHandler",
                "PVD_IRQHandler","NMI_Handler","HardFault_Handler","USART2_IRQHandler",
                "UART4_IRQHandler","USART3_IRQHandler","SysTick_Handler",
                "I2C1_EV_IRQHandler","I2C1_ER_IRQHandler"):
        require(re.search(rf" T {sym}$", symbols, re.M), "missing strong handler " + sym)
    for sym in ("NMI_Handler","HardFault_Handler","BusFault_Handler","MemManage_Handler","UsageFault_Handler"):
        func = dis.split("<" + sym + ">:",1)[-1].split("\n\n",1)[0]
        require("<DriverBoard_Fatal>" in func, "fatal shutdown missing " + sym)
    require(re.search(r"\bb(?:\.w)?\s+DriverBoard_Fatal", read("startup_stm32f407xx.s")), "default trap")
    print("PASS DriverBoard: HSI PLL, SWD, STBY, UART, encoders, traps, no WFI/WFE or HAL flash writers:", elf)

if __name__ == "__main__":
    audit(sys.argv[1])
