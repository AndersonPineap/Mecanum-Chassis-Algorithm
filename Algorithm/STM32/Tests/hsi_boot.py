"""Optional no-HSE cold boot test on actual Cortex-M images. Requires unicorn 2 and Arm GNU.

Model RCC ready/status bits and advance the HAL tick on request. This does not simulate
oscillator accuracy, interrupts, external loads, electrical timing or serial traffic.
"""
from pathlib import Path
import struct
import subprocess
import sys
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_HOOK_MEM_READ
from unicorn.arm_const import UC_CPU_ARM_CORTEX_M4, UC_ARM_REG_SP, UC_ARM_REG_PC


def boot(folder, pll_locks):
    symbols = {}
    for line in subprocess.check_output(["arm-none-eabi-nm", "--defined-only", folder / "DriverBoard.elf"],
                                        encoding="utf-8", errors="replace").splitlines():
        fields = line.split()
        if len(fields) == 3:
            symbols[fields[2]] = int(fields[0], 16)
    image = (folder / "DriverBoard.bin").read_bytes()
    sp, reset = struct.unpack_from("<II", image)
    cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M4)
    for address, length in [(0x08000000, 0x80000), (0x20000000, 0x20000),
                            (0x40000000, 0x70000), (0x42000000, 0x1000000),
                            (0x50060000, 0x1000), (0xe0000000, 0x100000)]:
        cpu.mem_map(address, length)
    cpu.mem_write(0x08000000, image)
    cpu.reg_write(UC_ARM_REG_SP, sp)

    def reg(addr):
        return int.from_bytes(cpu.mem_read(addr, 4), 'little')

    def put(addr, value):
        cpu.mem_write(addr, value.to_bytes(4, 'little'))

    cr, pll, cfgr = 0x40023800, 0x40023804, 0x40023808
    put(0x40020014, 1 << 12)  # STBY latch must be cleared before entering output mode
    put(cr, 0x00000083)  # only HSI is ready
    put(pll, 0x24003010)
    put(cr + 0x74, 1 << 27)  # power-on reset

    def write(uc, access, addr, size, val, user):
        if addr >= 0x42000000:
            bit = (addr - 0x42000000) // 4
            addr = 0x40000000 + (bit // 32) * 4
            mask = 1 << (bit % 32)
            val = reg(addr) | mask if val else reg(addr) & ~mask
            put(addr, val)
        if addr == 0x40020018 and val & (1 << 28):
            put(0x40020014, reg(0x40020014) & ~(1 << 12))
        if addr == cr and val & ((1 << 16) | (1 << 19)):
            raise AssertionError("HSE or CSS enabled")
        if addr == pll and val & (1 << 22):
            raise AssertionError("PLL source is HSE")
        if addr == cfgr and val & 3 == 1:
            raise AssertionError("HSE selected")
        if addr == 0x40020018 and val & (1 << 12):
            raise AssertionError("Bridge enabled")
        if addr in (0x40010044, 0x40010444) and val & (1 << 15):
            raise AssertionError("PWM enabled at boot")

    def read(uc, access, addr, size, val, user):
        if addr == cr:
            ready = pll_locks and (reg(cr) & (1 << 24)) and (reg(cr) & 2)
            put(cr, (reg(cr) & ~(1 << 25)) | (1 << 25 if ready else 0))
        if addr == cfgr and reg(cr) & (1 << 25) and reg(cfgr) & 3 == 2:
            put(cfgr, reg(cfgr) | 8)  # PLL switches only after lock

    def tick(uc, addr, size, user):
        put(symbols["uwTick"], reg(symbols["uwTick"]) + 1)

    def stop(uc, addr, size, user):
        uc.emu_stop()

    cpu.hook_add(UC_HOOK_MEM_WRITE, write, begin=0x40000000, end=0x42ffffff)
    cpu.hook_add(UC_HOOK_MEM_READ, read, begin=cr, end=cfgr)
    for name, hook in (("HAL_GetTick", tick), ("DriverBoard_Poll", stop), ("DriverBoard_Fatal", stop)):
        cpu.hook_add(UC_HOOK_CODE, hook, begin=symbols[name], end=symbols[name])
    cpu.emu_start(reset, 0, count=250000)
    target = "DriverBoard_Poll" if pll_locks else "DriverBoard_Fatal"
    pc = cpu.reg_read(UC_ARM_REG_PC)
    if pc != symbols[target]:
        raise AssertionError(f"{folder} expected {target}, PC={pc:08x}, CR={reg(cr):08x}, CFGR={reg(cfgr):08x}")
    if (reg(0x40020000) >> 24) & 3 != 1 or reg(0x40020014) & (1 << 12):
        raise AssertionError("PA12 not configured low")
    if pll_locks:
        # RCC, SysTick, UART BRRs (Cube HAL rounding), TIM1/TIM8 PWM and TIM7 tick.
        checks = {pll: 0x07005410, cfgr: 0x940a, symbols["SystemCoreClock"]: 168000000,
                  0xe000e014: 167999, 0x40004408: 364, 0x40004808: 364, 0x40004c08: 4375,
                  0x4001002c: 8399, 0x40010428: 167, 0x4001042c: 19999,
                  0x40001428: 83, 0x4000142c: 999}
        for address, expected in checks.items():
            if reg(address) != expected:
                raise AssertionError(f"{folder} @{address:08x} expected {expected}, got {reg(address)}")
        if folder.name in ("MonitorLB","MotorPreview","MotorPulse","MotorDeadzone","Ultimate"):
            for timer in (0x40000000,0x40000400,0x40000800,0x40000c00):
                lb=timer==0x40000800
                assert reg(timer)&1
                assert reg(timer+8)==(0x67 if lb else 3)
                assert reg(timer+0x18)==(0x6101 if lb else 0x6161)
                assert reg(timer+0x20)==(0x10 if lb else 0x11)
                assert reg(timer+0x28)==0
            assert reg(0x4000082c)==65535
            assert (reg(0x40020420)>>28)==2  # GPIOB AFRL PB7 AF2
            assert ((reg(0x40020400)>>14)&3)==2
            print("PASS MonitorLB PB7 TI2 rising clock; TIM2/3/5 quadrature")
        if folder.name == "EncoderAB":
            # Exercise the linked ISR with synthetic IDR levels. This is not a timing test.
            from unicorn.arm_const import UC_ARM_REG_LR
            handler = symbols["TIM6_DAC_IRQHandler"]
            assert reg(0x08000000 + 4*(16+54)) == (handler | 1)
            assert reg(0x40001028) == 83 and reg(0x4000102c) == 49
            assert reg(0x40001000) & 1 and reg(0x4000100c) & 1
            capture = symbols["_ZN11DriverBoard2ab12_GLOBAL__N_14liveE"]
            assert reg(capture + 64) == 1
            for i, (port, bit) in enumerate([(0,15),(1,3),(1,4),(1,5),(1,6),(1,7),(0,0),(0,1)]):
                for state in (1,0)*20:
                    put(0x40020010 + 0x400*port, state << bit)
                    cpu.reg_write(UC_ARM_REG_LR, symbols["DriverBoard_Poll"] | 1)
                    cpu.emu_start(handler | 1, 0, count=3000)
                    assert cpu.reg_read(UC_ARM_REG_PC) == symbols["DriverBoard_Poll"]
                for j in range(8):
                    assert reg(capture + 16*(j//2) + 4*(j%2)) == (40 if j <= i else 0)
            print("PASS EncoderAB TIM6 vector, timebase and all eight input counters")
    print(f"PASS {folder.name} HSE absent, PLL lock={pll_locks} -> {target}")


if __name__ == "__main__":
    for path in sys.argv[1:] or ["build/" + p for p in ("Monitor", "Bench", "Race", "Debug", "Release")]:
        for locked in (True, False):
            boot(Path(path), locked)
