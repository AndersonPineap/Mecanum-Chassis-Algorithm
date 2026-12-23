# 麦克纳姆底盘 · 算法与控制固件

本仓库包含当前在用的四轮麦克纳姆底盘控制源码、ESP32-C3 Wi-Fi 桥固件、Android 遥控 APP 以及本车私有标定和调试记录，便于在另一台电脑上直接编译、烧录和继续调参。

> 旧 STM32F407 直流电机驱动主板已停用（待维修），所有工程、构建和实车调试仅针对新版 **DriverBoard**。

## 目录结构

| 路径 | 内容 |
|---|---|
| `Algorithm/STM32/` | DriverBoard STM32F407VET6 主控固件（CMake + Ninja + arm-none-eabi） |
| `Algorithm/ESP32/` | ESP32-C3 Wi-Fi 桥固件（ESP-IDF v6.1，热点 `KumoriCar` / 密码 `Kumori123`） |
| `Algorithm/固件/HEX/` | 当前交付镜像：`Current.hex`（MotorLoop 单轮闭环台架版）、`Ultimate.hex`（本车私有 Ultimate 构建） |
| `Algorithm/固件/Source/` | 实车测试交接和验证文档 |
| `Algorithm/STM32/private/Ultimate/` | 本车私有标定 `vehicle.hpp` 和主控密钥 `vehicle.pcb3key`（已按要求纳入仓库） |
| `Algorithm/STM32/private/MotorDeadzone/` | 固定占空比、LB 稳态、闭环、航向 PD 的原始日志和实测记录 |
| `Android/` | KumoriRemote Android APP 源码、Gradle 工程和已构建的 Debug APK |
| `Algorithm/README.md` 等 | 更详细的模块说明、代码导读和标定方法 |

## 硬件与连接

- 主控：STM32F407VET6 DriverBoard，内部 HSI + PLL 168 MHz。
- 电机：LF、RF、RB 为双相编码器，LB 为单相 B 相测速（TIM4 PB7 上升沿，固件按 440 个/圈换算；LB 方向由混控指令和换向互锁管理，测速只有幅值）。
- 编码器和电机符号（当前固件）：`motorSign={1,-1,1,-1}`、`encoderSign={-1,1,1,1}`、`counts={1773,1759,440,1768}`、`maxCountsPerMs={20,20,5,20}`。
- ESP32-C3：热点 SSID `KumoriCar`，WPA2 密码 `Kumori123`，UDP `192.168.4.1:4073`。
- 板载 CH340C 串口：`COM7`（不同电脑可能不同），115200 8N1；输出 `V2`、`Y`、`CAL`、`BUS` 等诊断行。
- APP 主控密钥：`Algorithm/STM32/private/Ultimate/vehicle.pcb3key` 文件中的 32 位十六进制字符串，在 APP「设置 → 车辆连接」中填写；主控密钥与 Wi-Fi 密码不是同一个东西。
- 台架测试条件：电池断开、12 V / 1 A 限流、车轮架空、舵机断电。实车地面测试使用锂电池供电，先架空核对方向再落地。

## 当前固件与调参状态

`Algorithm/固件/HEX/Ultimate.hex` 是带本车密钥的私有 Race/Ultimate 构建（`vehicleApproved=true`、`calibrated=true`、`singlePhaseLB=true`），APP 中关闭「LQR 航向」使用 PD：

- `maxDuty=35%`、`maxRpm=70`（APP 快速档 75% 约对应 52.5 RPM，快速档调到 100% 最高 70 RPM）
- LF/RF/RB 正反向前馈 `{7.0, 0.20}`
- LB 单相前馈 `{3.0, 0.34}`（空中稳态扫描 `{2.58, 0.3254}` 加地面负载补偿）
- 轮速 PI：`kp=0.25`、`ki=0.35`、`rise=50%/s`、`fall=100%/s`
- `minDriveDuty={10,10,8,15}`、`reverseMs=150`、`reverseSamples=3`、`reverseTimeoutMs=1000`
- 航向 PD：`angle=0.8 %/°`、`rate=0.15 %/(°/s)`、`maxCorrection=12%`、`settledDps=2`、`settleMs=100`、`holdMs=20000`、`maxHeadingErrorDeg=30`
- 注意：`App/app.cpp` 会对 `DRIVERBOARD_LOOP`/`DRIVERBOARD_ULTIMATE` 构建覆盖 `motorSign`、`encoderSign`、`counts`、`maxCountsPerMs`（Ultimate 还会强制 `singlePhaseLB=true`），这四项改 `vehicle.hpp` 不会生效；其余参数直接改 [Algorithm/STM32/private/Ultimate/vehicle.hpp](Algorithm/STM32/private/Ultimate/vehicle.hpp) 后重新编译即可。
- LQR 参数尚未标定（`valid(true)=0`），APP 保持关闭 LQR；舵机限位仍是默认 500–2500 us，使用舵机前需逐路实测。

### 已完成的台架/地面验证

- 80 ms 固定占空比正反向门槛、手转 10 圈计数复核、LB 正反向稳态 PWM–转速扫描。
- LF/RF/RB 正向和反向 30 RPM 闭环阶跃：稳态占空比 13–15%，跟踪正常。
- 2026-12-23 地面航向 PD 复测：前进/后退 36–45 RPM 时偏航漂移 0.2–0.4°，原地旋转 ±90° 正常，短程横移 0.6–1.1 s 漂移 0.1–1.3°，全程故障 0、无持续振荡。
- 未完成/待验证：LQR 辨识、舵机行程标定、逐桥电流/VM/温升、LB 单相速度闭环、正式比赛许可和 10 分钟耐力演练。

详细信息见 [固件/测试交接](Algorithm/固件/Source/DriverBoard_测试交接.md)、[轮速与航向标定](Algorithm/STM32/tools/运动标定.md)、[固定占空比实测](Algorithm/STM32/private/MotorDeadzone/固定占空比实测.md)、[LB 稳态实测](Algorithm/STM32/private/MotorDeadzone/LB稳态PWM转速实测.md)、[本地闭环实测](Algorithm/STM32/private/MotorDeadzone/本地闭环MotorLoop实测.md)。

## STM32 构建与烧录

依赖：CMake ≥ 3.22、Ninja、arm-none-eabi GCC、Python 3。在本目录或 `Algorithm/STM32` 执行：

```powershell
cd Algorithm\STM32

# 普通台架/开发构建（示例：正向单轮闭环）
cmake --preset MotorLoop
cmake --build --preset MotorLoop

# 本车私有 Ultimate 构建（使用仓库内私有标定和密钥）
cmake --preset Ultimate -B build/private-ultimate `
  "-DDRIVERBOARD_KEY_FILE=$PWD\private\Ultimate\vehicle.pcb3key" `
  "-DDRIVERBOARD_CALIBRATION_DIR=$PWD\private\Ultimate"
cmake --build build/private-ultimate
Copy-Item build\private-ultimate\DriverBoard.hex ..\固件\HEX\Ultimate.hex -Force
```

修改私有 `vehicle.hpp` 后通常只需 `cmake --build build/private-ultimate`（再复制 HEX）；删除 `build/private-ultimate` 后才需要重新 configure。

烧录使用 STM32CubeProgrammer CLI 或 CubeIDE（SWD）：

```powershell
& "C:\Users\<用户名>\AppData\Local\stm32cube\bundles\programmer\2.24.0+st.1\bin\STM32_Programmer_CLI.exe" `
  -c port=SWD -w build\private-ultimate\DriverBoard.hex -v -hardRst
```

**注意**：ST-LINK 烧录后的软件复位会置 `faults=128 (Reset)`，Ultimate/Race 不会自动清除。烧录后请按一次板载物理 **NRST**，并保持车轮架空、车身静止，等 IMU 完成 100/100 校零（约 3–12 s）；正常启动应看到 `faults=0`、`resetReason=0x04000000`。

## ESP32-C3 编译与烧录

需要 ESP-IDF v6.1。热点参数写在 [Algorithm/ESP32/main/main.cpp](Algorithm/ESP32/main/main.cpp)：

```cpp
constexpr char apSsid[]="KumoriCar";
constexpr char apPassword[]="Kumori123";
```

```powershell
cd Algorithm\ESP32
. 'C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1'
$env:PYTHONUTF8='1'
idf.py -B build-race -D PCB3_CHANNEL=6 build
idf.py -B build-race -p COMx flash
```

USB Serial/JTAG 通常显示为新的 COM 口（例如本机 COM6）；烧录前确认没有旧的 `idf_monitor` 占用端口。启动日志只打印 `AP KumoriCar UDP 192.168.4.1:4073`，密码固定为编译期值，不再使用旧版 NVS 随机密码。

## Android APP

```powershell
cd Android
.\gradlew.bat assembleDebug
```

源码在 `Android/app/src/`，已构建的调试 APK 位于 `Android/KumoriRemote-debug.apk`（也可用 Gradle 重新生成到 `app/build/outputs/apk/debug/app-debug.apk`）。APP 连接参数：

- 热点名：`KumoriCar`
- 热点密码：`Kumori123`
- 主控密钥：`Algorithm/STM32/private/Ultimate/vehicle.pcb3key` 中那一行 32 位十六进制
- 车辆设置中关闭「LQR 航向」，使用 PD 航向

APP 当前只强制校验热点密码长度为 8–63 位，不再限制 `PCB3-XXXX` / 16 位十六进制格式；旧 APK 若仍校验旧格式，请使用本仓库重新构建的 APK。

## 地面调试与安全提示

1. 第一次上电或每次烧录后先车轮架空，确认 APP 连接、密钥匹配、`configured=1`、`faults=0` 再做小油门动作。
2. 地面测试使用锂电池和物理断电开关；先低档短程直行/后退，再横移和原地旋转，最后再提高速度。
3. 油纸/低摩擦地面会导致麦轮打滑、滑行变长：LB 单相开环速度可能偏快（把前馈往 `{2.58,0.3254}` 回调）或反向换向容易超时（必要时把 `reverseTimeoutMs` 放宽到 1500 ms）；PD 参数也可能需要按现场表现微调。
4. 故障码：`128=Reset`（ST-LINK 复位锁存，物理 NRST 后消失）、`2048=IMU`（校零超时/车身晃动，静止重新复位）、`64=Init`、`4=Encoder`、`16=Power`、`8=Deadline` 等；APP 显示「其他」多数是 Reset 等未单列位。
5. COM7 日志建议在测试前开启录制（115200 8N1），用于复盘 `Y`（偏航指令/角速度）与 `V2`（四轮 PWM/RPM/计数/故障）。
