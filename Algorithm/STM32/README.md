# DriverBoard 运控固件 · STM32F407 / C++17

当前仓库只保留一个比赛版本：**Ultimate**。它合并了原来的 Race 模式，并针对本车左后轮单相编码器硬件启用单相测速。Monitor、Bench、MotorPulse 等诊断/台架构建已移除。

主控使用内部 HSI + PLL，标称 168 MHz。OLED 顶行显示 `RAC` 和 `HSI`。APP 协议中的模式字段固定为 `1`，保持与现有 Kumori Remote APP 兼容。

- 主循环入口：[Function/app.cpp](Function/app.cpp) 中的 `DriverBoard_Poll()`
- 底层硬件访问：[Function/platform.cpp](Function/platform.cpp)
- 运动算法：[Function/motion.cpp](Function/motion.cpp)
- 控制器状态机：[Function/Security/control.cpp](Function/Security/control.cpp)
- 输出与安全监督：[Function/Security/output.cpp](Function/Security/output.cpp)、[Function/Security/watch.cpp](Function/Security/watch.cpp)、[Function/Security/commit.cpp](Function/Security/commit.cpp)
- 通信链路：[Function/Telecommunication/serial_port.cpp](Function/Telecommunication/serial_port.cpp)、[Function/Telecommunication/link.cpp](Function/Telecommunication/link.cpp)、[Function/Telecommunication/wire.cpp](Function/Telecommunication/wire.cpp)
- 姿态与显示：[Function/Peripheral/i2c_bus.cpp](Function/Peripheral/i2c_bus.cpp)、[Function/Peripheral/imu_step.cpp](Function/Peripheral/imu_step.cpp)、[Function/Peripheral/oled.cpp](Function/Peripheral/oled.cpp)

## App 目录结构

| 路径 | 内容 |
|---|---|
| `Function/` | 入口与公共核心：`app.cpp`、`platform.cpp`、`hardware.hpp`、`motion.cpp/.hpp`、`servo.hpp`、`DriverBoard.h` |
| `Function/Security/` | 控制状态机与安全保护：`control.*`、`session.cpp`、`commit.cpp`、`watch.*`、`output.*`、`drive.hpp`、`power_state.*` |
| `Function/Telecommunication/` | 通信协议与手机指令：`link.cpp`、`link_internal.hpp`、`serial_port.cpp`、`wire.*` |
| `Function/Peripheral/` | 传感器、显示与诊断：`imu.hpp`、`imu_step.cpp`、`i2c_bus.cpp`、`oled.cpp`、`indicators.hpp`、`lb_monitor.*` |

分层结构：

```text
app.cpp / platform.cpp
  启动顺序、主循环编排、编码器采样、按键、RNG
        │
        ├─▶ Peripheral：I2C1 总线 → IMU 采样/校零 → OLED 状态页
        ├─▶ Telecommunication：UART 中断收发 → 帧解析/认证 → ACK/诊断上报
        ├─▶ Security/control：会话、权限、解锁、组合动作、故障状态机
        │      └─▶ motion：麦克纳姆混向、航向保持、轮速闭环
        └─▶ Security/commit → output/watch
              输出提交、PWM/舵机写入、寄存器回读、TIM7/PVD 监督
```

| 模块 | 主要文件 | 职责 |
|---|---|---|
| 启动与主循环 | [app.cpp](Function/app.cpp)、[platform.cpp](Function/platform.cpp) | 初始化顺序、`DriverBoard_Poll()` 编排、编码器采样、按键、RNG 熵源 |
| 运动算法 | [motion.hpp](Function/motion.hpp)、[motion.cpp](Function/motion.cpp) | 四轮目标混合、航向 PD/LQR、轮速前馈+PI、堵转/反向监督、参数合法性 |
| 控制状态机 | [control.hpp](Function/Security/control.hpp)、[control.cpp](Function/Security/control.cpp)、[session.cpp](Function/Security/session.cpp) | 会话防重放、配置/解锁/输入/组合步骤、租约/超时、故障与恢复 |
| 协议链路 | [wire.cpp](Function/Telecommunication/wire.cpp)、[serial_port.cpp](Function/Telecommunication/serial_port.cpp)、[link.cpp](Function/Telecommunication/link.cpp) | COBS/CRC/HMAC、UART 中断与环形缓冲、收帧、ACK、诊断行 |
| 输出与监督 | [output.cpp](Function/Security/output.cpp)、[watch.cpp](Function/Security/watch.cpp)、[commit.cpp](Function/Security/commit.cpp)、[power_state.cpp](Function/Security/power_state.cpp) | TIM1/TIM8 输出、寄存器回读、TIM7 1 ms tick、PVD、看门狗、租约超时与故障提交 |
| 姿态与显示 | [imu.hpp](Function/Peripheral/imu.hpp)、[i2c_bus.cpp](Function/Peripheral/i2c_bus.cpp)、[imu_step.cpp](Function/Peripheral/imu_step.cpp)、[oled.cpp](Function/Peripheral/oled.cpp) | I2C 总线恢复、IMU 识别/配置/采样/校零、OLED 页面与指示灯 |
| 左后轮单相测速 | [lb_monitor.hpp](Function/Peripheral/lb_monitor.hpp)、[lb_monitor.cpp](Function/Peripheral/lb_monitor.cpp) | TIM4 PB7 上升沿计数、滑动窗口转速与 `LB_B` 诊断行 |

内部共享接口只在 `Function/` 内使用：

- `app_internal.hpp`：主循环与平台采样之间的接口
- `power_state.hpp`：输出/监督/提交模块共享状态
- `panel_internal.hpp`：I2C 总线、IMU 步骤、OLED 之间共享状态
- `link_internal.hpp`：串口底层与协议链路之间共享缓冲

## 主循环：每一轮做什么

`DriverBoard_Poll()` 保持确定性轮询顺序，不使用 RTOS：

```text
DriverBoard_Poll()
  1. Guard { reconcile(chassis); }      同步中断暂存的故障/掉线/暂停事件
  2. pollImu(chassis)                  I2C 总线恢复、IMU 状态机、采样
  3. chassis.tick(ms)                  IMU 超时、owner 超时、租约超时、组合步骤计时
  4. measure()                         约每 20 ms 读四路编码器 → Motion::sample
  5. button()                          SW2 翻页（不参与电机控制）
  6. refill()                          RNG 熵源补充
  7. 检查调试器/输出许可状态           调试器接入时禁止输出
  8. 若已故障或已暂停 → 提前 commit     切断输出
  9. receive(chassis)                  收包 → Controller::handle → ACK
 10. commit(chassis)                   生成并提交 PWM/舵机，回读校验
 11. panel(chassis, page)              OLED 与指示灯
 12. report(chassis)                   V2 / LB_B / Y / CAL / BUS 诊断行
 13. progress(sampled)                 主循环/采样进度检查、喂看门狗
```

关键点：

- 运动采样不依赖通信任务，固定按约 20 ms 推进；
- 读帧前若有故障会先执行第 8 步的 `commit()`，避免旧指令继续驱动；
- `receive()` 内遇到 STOP 会先撤旧输出再处理其他帧；
- TIM7 每 1 ms 独立检查租约、超时、PVD、时钟和桥臂寄存器，不依赖主循环到达。

### 三条核心讲解链路

**上电到可以运动**

```text
main()
  DriverBoard_EarlySafe()      safePins()，记录复位原因
  HAL_Init / 时钟 / MX_Init
  DriverBoard_Init()
    startProtection()          关输出、启动 TIM7、PVD、看门狗
    RNG + Tuning + 车辆许可    读取标定参数和密钥状态
    启动编码器与 TIM 输入
    startSerial()              根据是否有密钥打开接收中断
  while(1) DriverBoard_Poll()
      首次执行开始 IMU 识别、配置、100 个静止样本校零
      手机 HELLO → POLL → CONFIG → BEGIN → UNLOCK → INPUT
```

**一帧遥控指令**

```text
UART RX 中断（serial_port.cpp）
  → 环形缓冲
  → link.cpp collect() 组帧
  → wire.cpp 校验 COBS / CRC16 / HMAC-SHA256
  → link.cpp receive() 处理 STOP 优先级
  → Controller::handle() 校验会话 fresh / sid / seq / nonce / tick
  → Controller::apply() 判断配置、解锁、权限，更新 Motion
  → Motion::sample() 约 20 ms 更新四轮 RPM 和 PWM 目标
  → commit() 生成 Frame，写入 TIM1/方向脚/STBY，回读核对
  → ACK 经 wire.cpp 签名后发送
```

无密钥、未配置、未解锁、未完成 IMU 校零或已有故障时，运动命令都会在权限检查处被拒绝。

**故障与停车**

```text
PVD / TIM7 / 串口中断 / 主循环检测
  → protect() 根据原因选择：
       Power          立即 disableOutputs，3 ms 后确认 Power 故障
       Deadline/Imu   pauseOutputs：撤桥、舵机保持、标记 outputInterrupted
       Pins/Servo     回读不一致，emergency 锁存故障
  → 主循环 reconcile() 将中断暂存事件同步给 Controller
  → Controller::pauseMotion() / trip() / disconnect()
  → commit() 确保 STBY 拉低、TIM1/TIM8 输出关闭
```

### 控制器状态速览

| 状态 | 典型条件 | 行为 | 退出 |
|---|---|---|---|
| 未配置 | 上电 / 无有效配置 | 无输出 | `CONFIG` 通过 |
| 锁定待机 | 已配置、未开始比赛 | 可同步配置；允许锁定状态下的舵机试动/单轮 Jog | `BEGIN` 开始 600 秒比赛 |
| 比赛已开始 | `race=true`、未解锁 | 倒计时，不接受行驶输入 | `UNLOCK` 成功 |
| 已解锁 | `unlocked=true`，有 700 ms 运动租约 | 接收 `INPUT` 驱动 | STOP / 租约超时 / 故障 |
| 暂停 | `outputPaused=true` | 电机撤桥，舵机按策略保持 | 新指令 / 重新解锁 |
| 故障 | `faults!=0` | 输出关闭，部分故障可 `CLEAR` | `CLEAR` + 静止 + 条件恢复 |
| 断开 | owner 超时 / RELEASE | 清会话、清舵机状态 | 重新 HELLO |

注意：`Trial`/`Jog` 调试接口保留，但不再是独立台架模式；正常比赛仍必须经过 `BEGIN → UNLOCK → INPUT`。

### 必须保持的安全不变量

1. 上电先 `safePins()`，未完成解锁前不输出电机；
2. 所有输出前检查 `keyed`、`outputsApproved`、故障和 IMU 状态；
3. 每次提交后检查 `bridgeAgrees()` / `servoAgrees()`，不一致即撤输出；
4. TIM7 独立监督租约、主循环进度、PVD、时钟和看门狗；
5. 链路断开、租约到期、PVD 欠压都会撤桥；
6. 看门狗复位后不自动恢复驱动，诊断仍可启动；
7. 控制顺序和阈值不能随意改动，任何改动都需通过主机测试和固件构建审计。

## 硬件与通信

- 四轮顺序：LF、RF、LB、RB；正方向为车轮向前（轮顶朝车头）。
- 电机 PWM：TIM1 四通道，20 kHz；PWM 上限 `maxDuty=80%`。
- 编码器：LF/RF/RB 使用 TIM2/3/5 双相计数；LB 使用 TIM4 PB7 单相上升沿计数，443 脉冲/圈，只能测转速幅值。
- IMU/OLED 共用 I2C1（PB8/PB9）；OLED 地址 `0x3C`，IMU 地址 `0x68`。
- 遥控链路：USART2 接 ESP32-C3；UART4 接 HC-05；USART3 接 CH340C 诊断串口，115200 8N1。
- 诊断文本：每约 100 ms 输出 `V2` 和 `LB_B`，每次有效采样输出 `Y`，每 500 ms 输出 `CAL`、`BUS`。
- 舵机：TIM8 三路 50 Hz，脉宽范围来自 `vehicleServoLimits`。
- 电池、保护与接线细节见[硬件保护指南](../../Hardware_Design/新版PCB_硬件保护开发指南.md)。

## 本车标定

本车唯一标定文件为 [private/Ultimate/vehicle.hpp](private/Ultimate/vehicle.hpp)，密钥为 `private/Ultimate/vehicle.pcb3key`。关键参数：

- `vehicleApproved=true`、`vehicleGyroSign=-1`、`calibrated=true`、`singlePhaseLB=true`
- `motorSign={1,-1,1,-1}`、`encoderSign={-1,1,1,1}`
- `counts={1773,1759,443,1768}`、`maxCountsPerMs={20,20,5,20}`
- `maxDuty=80`、`maxRpm=150`、`minDriveDuty={10,10,8,15}`
- LF/RF/RB 前馈 `{7.0, 0.20}`；LB 前馈 `{3.2, 0.38}`
- 轮速 PI `kp=0.30`、`ki=0.45`，`rise=100`、`fall=100`
- 换向 `reverseMs=100`、`reverseSamples=3`、`reverseTimeoutMs=1500`
- APP 档位：慢速默认 25%、快速默认 100%；旋转档位慢速 20%、快速 55%
- 航向 PD `{angle=2.2, rate=0.20}`、`maxCorrection=12`
- 小陀螺 `spinRateDps=90`、`spinKp=0.40`、`spinKi=1.00`、`spinLimit=55`、`spinTranslate=20`（顺时针旋转闭环 + 场地系平移补偿）
- LQR 参数尚未标定，APP 必须关闭 LQR。

所有参数直接对 `vehicle.hpp` 生效，`app.cpp` 不再覆盖任何标定量。

## 构建与烧录

需要 CMake ≥ 3.22、Ninja、arm-none-eabi GCC、Python 3。在本目录执行：

```powershell
cmake --preset Ultimate
cmake --build --preset Ultimate
```

默认标定目录和密钥路径已经指向 `private/Ultimate/`，产物位于 `build/Ultimate/`：

- `DriverBoard.elf`
- `DriverBoard.hex`
- `DriverBoard.bin`
- `DriverBoard.map`
- `SHA256SUMS`

`private/Ultimate/` 是当前唯一生效的车辆配置和密钥目录。

每次构建会自动运行 `Scripts/Agent Scripts/audit.py` 和 `Scripts/Agent Scripts/verify_image.py`。更新交付固件：

```powershell
Copy-Item build\Ultimate\DriverBoard.hex ..\固件\HEX\Ultimate.hex -Force
```

烧录使用 SWD，ASCII 路径避免中文路径问题：

```powershell
& "C:\Users\<用户名>\AppData\Local\stm32cube\bundles\programmer\2.24.0+st.1\bin\STM32_Programmer_CLI.exe" `
  -c port=SWD -w build\Ultimate\DriverBoard.hex -v -hardRst
```

烧录后 ST-LINK 软件复位可能留下 `faults=128 (Reset)`，需要按一次物理 NRST；保持车轮架空、车身静止，等待 IMU 完成 100 个静止样本校零。正常启动应看到 `faults=0`、`resetReason=0x04000000`。

## 离线测试

本机 MinGW 构建示例（`C:\Program Files\mingw64\bin` 可替换为自己的路径）：

```powershell
cmake -S "Scripts/Agent Scripts" -B "Scripts/Agent Scripts/build" -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ `
  -DCMAKE_C_FLAGS=-BC:/PROGRA~1/mingw64/bin/ `
  -DCMAKE_CXX_FLAGS=-BC:/PROGRA~1/mingw64/bin/ `
  -DCMAKE_EXE_LINKER_FLAGS=-static
cmake --build "Scripts/Agent Scripts/build"
ctest --test-dir "Scripts/Agent Scripts/build" --output-on-failure
```

当前 57 项主机测试全部通过，覆盖协议编解码、运动分配与航向控制、状态机权限、IMU 总线与 OLED、板级启动、制动/故障保护以及 Android 协议互测模型。固件只保留 Ultimate 单一比赛版本，`cmake --preset Ultimate` 可完成构建和镜像审计。
