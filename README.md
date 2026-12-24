# 麦克纳姆底盘 · 算法与控制固件

本仓库包含当前在用的四轮麦克纳姆底盘控制源码、ESP32-C3 Wi-Fi 桥固件、Android 遥控 APP


## 目录结构

| 路径 | 内容 |
|---|---|
| `Algorithm/STM32/` | DriverBoard STM32F407VET6 主控固件（CMake + Ninja + arm-none-eabi） |
| `Algorithm/ESP32/` | ESP32-C3 Wi-Fi 桥固件（ESP-IDF v6.1，热点 `KumoriCar` / 密码 `Kumori123`） |
| `Algorithm/固件/HEX/` | 唯一交付镜像：`Ultimate.hex`（本车私有 Ultimate 构建） |
| `Algorithm/固件/Source/` | 实车测试交接和验证文档 |
| `Algorithm/STM32/private/Ultimate/` | 本车私有标定 `vehicle.hpp` 和主控密钥 `vehicle.pcb3key`（已按要求纳入仓库） |
| `Android/` | KumoriRemote Android APP 源码、Gradle 工程和已构建的 Debug APK |
| `Algorithm/README.md` 等 | 更详细的模块说明、代码导读和标定方法 |

## 硬件与连接

- 主控：STM32F407VET6 DriverBoard，内部 HSI + PLL 168 MHz。
- 电机：LF、RF、RB 为双相编码器，LB 为单相 B 相测速（TIM4 PB7 上升沿，固件按 443 个/圈换算；LB 方向由混控指令和换向互锁管理，测速只有幅值）。
- 编码器和电机符号（当前固件）：`motorSign={1,-1,1,-1}`、`encoderSign={-1,1,1,1}`、`counts={1773,1759,443,1768}`、`maxCountsPerMs={20,20,5,20}`。
- ESP32-C3：热点 SSID `KumoriCar`，WPA2 密码 `Kumori123`，UDP `192.168.4.1:4073`。
- 板载 CH340C 串口：`COM7`（不同电脑可能不同），115200 8N1；输出 `V2`、`Y`、`CAL`、`BUS` 等诊断行。
- APP 主控密钥：`Algorithm/STM32/private/Ultimate/vehicle.pcb3key` 文件中的 32 位十六进制字符串，在 APP「设置 → 车辆连接」中填写；主控密钥与 Wi-Fi 密码不是同一个东西。
- 台架测试条件：电池断开、12 V / 1 A 限流、车轮架空、舵机断电。实车地面测试使用锂电池供电，先架空核对方向再落地。

## 当前固件与调参状态

`Algorithm/固件/HEX/Ultimate.hex` 是唯一带本车密钥的私有 Ultimate 比赛构建（`vehicleApproved=true`、`calibrated=true`、`singlePhaseLB=true`），APP 中关闭「LQR 航向」使用 PD：

- `maxDuty=80%`、`maxRpm=150`（APP 快速档 100% 对应最高约 150 RPM；慢速档默认 25%）
- LF/RF/RB 正反向前馈 `{7.0, 0.20}`
- LB 单相前馈 `{3.2, 0.38}`（2026-12-24 油纸地面调参）
- 轮速 PI：`kp=0.30`、`ki=0.45`、`rise=100%/s`、`fall=100%/s`
- `minDriveDuty={10,10,8,15}`、`reverseMs=100`、`reverseSamples=3`、`reverseTimeoutMs=1500`
- 航向 PD：`angle=2.2 %/°`、`rate=0.20 %/(°/s)`、`maxCorrection=12%`、`settledDps=2`、`settleMs=100`、`holdMs=20000`、`maxHeadingErrorDeg=30`
- 小陀螺模式：APP 顶部「小陀螺」按钮切换；进入后 WS2812B 红灯闪烁、蜂鸣器长鸣 5 s、舵机保持锁定，方向控制变为前进/后退两个按键。固件使用独立路径做顺时针 90 °/s 偏航角速度 PI 与场地坐标系平移补偿（平移上限 20%），OLED 状态显示 `SPIN`。
- 所有参数直接改 [Algorithm/STM32/private/Ultimate/vehicle.hpp](Algorithm/STM32/private/Ultimate/vehicle.hpp) 后重新编译即可，`app.cpp` 不再覆盖标定量。
- LQR 参数尚未标定（`valid(true)=0`），APP 保持关闭 LQR；舵机限位仍是默认 500–2500 us，使用舵机前需逐路实测。

## 固件代码结构

STM32 的 `Function` 文件夹按职责分为三组：

- `Function/Security/`：控制状态机与安全保护（`control`、`session`、`commit`、`watch`、`output`、`drive`、`power_state`）
- `Function/Telecommunication/`：通信协议与手机指令（`wire`、`serial_port`、`link`）
- `Function/Peripheral/`：传感器、显示与诊断（`imu`、`imu_step`、`i2c_bus`、`oled`、`indicators`、`lb_monitor`）

固件只保留唯一 Ultimate 比赛模式；原 Monitor/台架模式、MotorPulse 等诊断构建和 `Current.hex` 已清理。详细文件说明见 [Algorithm/STM32/README.md](Algorithm/STM32/README.md)。

### 已完成的台架/地面验证

- 80 ms 固定占空比正反向门槛、手转 10 圈计数复核、LB 正反向稳态 PWM–转速扫描。
- LF/RF/RB 正向和反向 30 RPM 闭环阶跃：稳态占空比 13–15%，跟踪正常。
- 2026-12-23 地面航向 PD 复测：前进/后退 36–45 RPM 时偏航漂移 0.2–0.4°，原地旋转 ±90° 正常，短程横移 0.6–1.1 s 漂移 0.1–1.3°，全程故障 0、无持续振荡。
- 未完成/待验证：LQR 辨识、小陀螺模式实车验证与旋转速度/平移速度整定、舵机行程标定、逐桥电流/VM/温升、LB 单相速度闭环、正式比赛许可和 10 分钟耐力演练。

详细信息见 [固件/测试交接](Algorithm/固件/Source/DriverBoard_测试交接.md)、[轮速与航向标定](Algorithm/STM32/Scripts/Agent Scripts/运动标定.md)。

## STM32 构建与烧录

依赖：CMake ≥ 3.22、Ninja、arm-none-eabi GCC、Python 3。在本目录或 `Algorithm/STM32` 执行：

```powershell
cd Algorithm\STM32

# 唯一 Ultimate 比赛构建（默认使用 private/Ultimate 标定和密钥）
cmake --preset Ultimate
cmake --build --preset Ultimate
Copy-Item build\Ultimate\DriverBoard.hex ..\固件\HEX\Ultimate.hex -Force
```

修改私有 `vehicle.hpp` 后通常只需 `cmake --build --preset Ultimate`（再复制 HEX）；只有删除 `build/Ultimate` 后才需要重新 configure。

烧录使用 STM32CubeProgrammer CLI 或 CubeIDE（SWD）：

```powershell
& "C:\Users\<用户名>\AppData\Local\stm32cube\bundles\programmer\2.24.0+st.1\bin\STM32_Programmer_CLI.exe" `
  -c port=SWD -w build\Ultimate\DriverBoard.hex -v -hardRst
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
3. 油纸/低摩擦地面会导致麦轮打滑、滑行变长：LB 单相开环速度可能偏快（把前馈往 `{2.58,0.3254}` 回调）；当前 `reverseTimeoutMs` 已放宽到 1500 ms，PD 参数按现场表现微调。
4. 故障码：`128=Reset`（ST-LINK 复位锁存，物理 NRST 后消失）、`2048=IMU`（校零超时/车身晃动，静止重新复位）、`64=Init`、`4=Encoder`、`16=Power`、`8=Deadline` 等；APP 显示「其他」多数是 Reset 等未单列位。
5. COM7 日志建议在测试前开启录制（115200 8N1），用于复盘 `Y`（偏航指令/角速度）与 `V2`（四轮 PWM/RPM/计数/故障）。

## Q&A

### Q1：开环控制 + 陀螺仪纠偏，理论上就能让小车稳定行走，为什么还要采用闭环控制？

开环 + 航向 PD 只能保证“车头方向大致稳定”，不能保证四个轮子真的按运动学目标转速转动。两者控制的是不同的环：

- 外环航向 PD：根据偏航角和角速度输出纠偏量，只负责车头正不正；
- 内环轮速 PI + 前馈：根据目标 RPM 和编码器实测 RPM 调整每个轮子的占空比，负责每个轮子是否转到该有的转速。

短时间、同一块地面、同一电池电压下，开环占空比接近，车确实能直行；但存在三类问题：

1. **四轮一起变慢，航向 PD 发现不了**：电池压降 20% 时四个轮子同时变慢，车头仍然是正的，偏航误差约为 0，PD 不动作，车看起来“稳定直行”，实际速度和里程都少了 20%。
2. **四轮不一致，PD 只能掩盖不能修正**：左右轮不一致会让车偏航，PD 可以用额外差速拉回来，但车是在“拧着走”；前后轮不一致会导致直行斜走、横移拐弯或旋转中心漂移，航向 PD 无法修正平移方向。
3. **低速、起步和负载变化**：开环在低速死区、静摩擦、电机启动电压和地面阻力变化下非线性明显，容易出现起步顿挫、负载后掉速、不同地面速度差异大。

轮速闭环的作用是让每个轮子先跟上目标 RPM，使麦克纳姆底盘的四轮速度比真正成立；航向 PD 只需要处理很小的残余偏航。当前固件中 LF/RF/RB 为前馈 + PI，LB 为单相编码器，只使用前馈。

### Q2：区别于其他队伍采用纯 PID 算法，为什么采用 PI + 前馈？

“PID”通常是对外环或位置/循线环路的统称，并不代表只能用一个 PID。本车实际是串级控制，P、I、D 分别用在合适的位置：

- 航向环：PD（角度比例 + 角速度微分）；
- 轮速环：PI + 前馈（比例 + 积分 + 标定模型）。

轮速环不直接加 D 项，主要因为：

- 编码器测速存在量化噪声，再对转速误差求导会放大噪声；
- 目标转速是阶跃变化的，误差直接求导会在指令跳变时产生微分冲击；
- 电机和车轮本身有惯性和低通特性，速度环 D 项收益有限，反而容易让 PWM 抖动。

前馈使用标定得到的“占空比–转速”关系，目标一变化立即给出基础占空比：

```text
LF/RF/RB：占空比 ≈ 7.0 + 0.20 × 目标RPM
LB：      占空比 ≈ 3.2 + 0.38 × 目标RPM
```

P 项快速修正当前误差，I 项累积消除电池压降、摩擦、负载等带来的稳态误差。三者分工如下：

| 部分 | 作用 | 负责内容 |
|---|---|---|
| 前馈 | 快速给出基础占空比 | 已知的转速–占空比标定关系 |
| P | 快速修正当前误差 | 瞬态偏差、起步响应 |
| I | 累积消除稳态误差 | 电池压降、摩擦、负载、模型误差 |

其他队伍多用纯 PID，通常是因为 PID 通用、无需标定就能跑通，或他们的 PID 本身是循线/位置外环；本车没有位置轨迹输入时，在轮速内环加 D 收益不大。后续若做自动段固定距离，会再增加位置/里程外环，那一层才会采用 PID 类结构。

### Q3：为什么底盘不采用 LQR 或其他更高级的算法？

当前底盘的核心问题是“速度指令 → 四轮目标 RPM → PWM 跟踪 + 航向稳定”，不是多变量强耦合的最优控制问题：

1. **运动学已经完成解耦**：麦克纳姆底盘是全向底盘，给定 `vx、vy、ω` 后可直接解算出四轮目标转速；每个轮子由独立的轮速 PI + 前馈闭环控制，航向由 PD 修正。结构简单、可解释、易调参、故障容易定位。
2. **LQR 依赖准确模型和完整状态**：LQR 需要状态空间模型并测量全部状态。实车存在麦轮打滑、地面摩擦变化、电池压降、负载变化、电机死区、通信延迟，以及 LB 单相编码器只能测幅值等问题；模型失配时，LQR 未必优于调好的串级 PI + 前馈。
3. **缺少完整定位与横向状态**：当前只有 IMU 和编码器，编码器积分会因打滑漂移，没有视觉、激光或全局定位。缺少可靠位置/横向误差时，全底盘 LQR 也无法把车控制到期望位置。
4. **更高级算法成本更高**：MPC 需要模型、滚动优化和更高算力；滑模控制容易抖振，对电机和 PWM 不友好；自适应控制需要在线辨识；Pure Pursuit、Stanley 等方法更适合循线或路径跟踪，而不是当前的遥控速度指令。

固件中保留了可选的**航向 LQR**（`private/Ultimate/vehicle.hpp` 中的 `t.lqr`，配合离线工具 `Scripts/Agent Scripts/yaw_lqr.py`），但它只替代航向 PD，不负责路径和横向位置，且当前未用实车数据辨识标定，APP 中保持关闭。只有当后续具备可靠定位/里程、需要轨迹跟踪或高速强机动控制时，LQR/MPC 才更值得投入。
