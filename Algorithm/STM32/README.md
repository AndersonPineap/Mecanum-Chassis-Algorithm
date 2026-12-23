# DriverBoard 运控固件 · STM32CubeMX / C++17

现用板名统一写作 DriverBoard。STM32 自定义 C 入口沿用 `DriverBoard_` 前缀，C++ 命名空间为 `DriverBoard`，构建变量使用 `DRIVERBOARD_`。历史记录、旧包和已有配对信息保持原样。通用 OLED 顶行用 MON、BEN、RAC 表示监测、台架和比赛模式，末位是页码。专项诊断的前两页保留原有标题和编号。请用随新版发布的监测页，兼容旧串口日志。

本工程通过 Kumori Remote 2.0 的 V2 报文控制四个麦克纳姆轮和三路舵机。只面向新版 DriverBoard。待维修实物板继续停用。

**正式时钟方案为 HSI + PLL，标称 168 MHz。** Monitor、Bench 和比赛版 Race 共用 [SystemClock_Config](Core/Src/main.c#L126)，Debug、Release 及单车构建也沿用这套配置。复位后不启动、不等待 X1，也不启用只监测 HSE 的 CSS。OLED 顶行带有模式名和 HSI 标记。[构建检查](tools/audit.py) 会拒绝改回 HSE 的配置。

**当前进度。** 车主已确认 HSI Monitor 在新板上正常启动、OLED 正常显示、串口可收到消息。车主在 IMU70 测试版上确认 ID 为 `0x70` 的模块工作正常。正式版按 SW2 两次查看第三页，校零后按所用驱动显示 `MPU6500 OK` 或 `MPU6050 OK`。默认 Monitor 不含执行器使能代码。交付的所有公开镜像都未写入单车密钥，OLED 显示 `NO KEY`，只有本地诊断。下一步用单车 Monitor 在隔离负载时验证手机握手和配置回执。车辆参数标定及执行器验证待完成。

| 用途 | 入口 |
|---|---|
| 原理图网络、保护和接线 | [硬件保护指南](../../Hardware_Design/新版PCB_硬件保护开发指南.md)、[只读核对脚本](tools/check_driverboard.py) |
| 代码总体导读 | [代码导读](代码导读.md)、[分层结构与主循环](代码导读.md#1-分层结构) |
| CubeMX 与主循环 | [STM32.ioc](STM32.ioc)、[main.c](Core/Src/main.c)、[app.cpp](App/app.cpp)、[platform.cpp](App/platform.cpp) |
| APP 协议与状态机 | [对接指南](../STM32F407_遥控系统固件对接.md)、[收发](App/link.cpp)、[串口底层](App/serial_port.cpp)、[编解码](App/wire.cpp)、[控制器](App/control.cpp)、[会话](App/session.cpp) |
| 运控与输出 | [运动算法](App/motion.cpp)、[舵机](App/servo.hpp)、[输出登记与回读](App/output.cpp)、[监督与中断](App/watch.cpp)、[提交与进度](App/commit.cpp)、[单车标定与 LQR](tools/运动标定.md) |
| 姿态与显示 | [IMU 校零与检查](App/imu.hpp)、[I2C 总线](App/i2c_bus.cpp)、[IMU 采样步骤](App/imu_step.cpp)、[OLED 页面](App/oled.cpp) |
| 离线证据 | [本次验证](验证记录.md)、[Android 互测](Tests/android/README.md)、[交付文件](../固件/Source/PCB3-V2-运控联调/使用说明.md) |

## NRST 后的 I²C 恢复

OLED 和 IMU 共用 PB8/SCL、PB9/SDA。主控复位时外设可能还有电，若数据线保持低电平，旧版会一直等待空闲。新版从启动约 100 ms 开始，在第一笔通信前检查一次。线被拉低或控制器忙时，暂时切到开漏模式。SCL 可用而 SDA 被拉低时尝试 9 个恢复时钟，释放后发 STOP，再恢复 I²C1。SCL 持续为低时不强推高电平。不在运行中抢占总线，不延长校零期限，不自动清除故障。

USART3 每 500 ms 重发本次启动记录。BUS 行依次是 BUS、DriverBoard、初始 SCL、初始 SDA、初始 BUSY、恢复时钟数、是否已允许首笔通信。最后一位仅表示总线启动条件满足。校零进度看 CAL，运行状态看 V2。

| 示例 | 含义 |
|---|---|
| `BUS,DriverBoard,1,1,0,0,1` | 启动时总线空闲 |
| `BUS,DriverBoard,1,0,1,9,1` | 初始 SDA 低，9 个时钟后总线恢复 |
| `BUS,DriverBoard,1,0,1,9,0` | 尝试恢复后仍未就绪 |

## 启动音和指示灯

上电或 NRST 后进入主循环时播放一次四声启动音（620 ms），绿灯按 2.4 秒周期呼吸。ST-LINK、Type-C 和传感器状态均不改变灯光和声音。若在主循环前因致命故障停机，无法给出提示。

绿灯仅表示启动提示已执行。请看 OLED 和 V2 的故障码、IMU 就绪位和 STBY。校零仍需连续 100 个静止样本，第 3 秒起检查数据新鲜度，最迟第 12 秒完成，运行中 IMU 数据超过 100 ms 先撤输出，连续 200 ms 无有效采样再锁存故障。软件复位保护 128 和 IMU 故障 2048 仍可锁定输出。

[串口监测页](tools/传感器监测.html) 只读。USART3 不再识别连接标记或发送 POST。每 500 ms 输出 CAL,DriverBoard,启动毫秒数,数据新鲜标志,连续校零样本数,样本年龄毫秒数。

## 内部时钟与赛前检查

[时钟初始化](Core/Src/main.c#L126) 使用出厂校准的内部 RC。标称 16 MHz ÷ 16 × 336 ÷ 2 得到 168 MHz，Q 取 7 得到 48 MHz 供 RNG 使用。APB1 为 42 MHz，APB2 为 84 MHz。TIM7 仍按 1 ms 监督，TIM1 电机 PWM 为 20 kHz，TIM8 舵机为 50 Hz。CubeMX 中的 HSE_VALUE 只是未启用的参数。PH0、PH1 不分配给外设。

[clockReady](App/hardware.hpp#L38) 检查 HSI、PLL 就绪位、时钟来源和分频值。启动时 PLL 锁定失败会在串口和屏幕初始化前停机。运行中若仍能执行监督代码，时钟配置异常会关闭执行器并锁存 Clock 故障。TIM7 与 SysTick 共用主时钟，均无法测出整体频偏。保留独立看门狗和原有断链时限。

1. 先隔离电机和舵机，使用 Monitor，确认 CH340C 在 115200 8N1 持续收到 V2 行，毫秒数递增。屏幕顶行的 HSI 是固件标识。
2. 用独立秒表对照冷机和热机连续 60 秒的串口毫秒差。若相对偏差为 1%，10 分钟约差 6 秒，1500 µs 的脉冲约差 15 µs。用比赛计时器核对 600 秒期限，避免把 APP 剩余秒数当作独立时钟。
3. 单车版本在台架复测两路连续舵机回中有无爬行，核对夹爪限位、串口稳定性、失联停车和完整比赛时长。板载 CH340C 负责 USB 转串口，F407 只使用 UART。

参考 [STM32F407 数据手册表 34](https://www.st.com/resource/en/datasheet/stm32f407ie.pdf#page=105) 和 [RM0090 §7.2](https://www.st.com/resource/en/reference_manual/rm0090-stm32f407-advanced-armbased-32bit-mcus-stmicroelectronics.pdf#page=221)。HSI 在 25 °C 的出厂校准指标为 ±1%，−10 到 85 °C 的表征范围为 ±4%。表中条件与装车后不同，整车误差需要实测。

## MotorPulse 单轮带电台架版

此预设能实际启用电机桥。禁止接电池或落地使用。使用独立限流和断能装置，保持车身稳固、轮子悬空、舵机断电，手和导线远离轮子。DC 输入电流无法证明绕组峰值与 VM 尖峰合格。优先用等效负载、单路电流测量及示波器验证。未验证实际带载能力。

烧录 DriverBoard-MotorPulse-HSI-20pct-160ms.hex 后检查 LIVE 20 PCT 160 MS，STBY 0、FAULT 0，脱离调试器，保持静止等待 READY。复位时松开 SW2。短按 50 至 450 ms 选择 LF、RF、LB、RB，每次等 READY 再按。选择约 10 秒后失效。选定后按住 1.2 秒触发一次正向请求，方向未经实车核对。最长 160 ms，正常每 8 ms 升一级，从 1% 至 20%，峰值仅维持最后 8 ms。PULSE 行在占空比变化时加发。以上为软件设定，不能由此推断电机实际电流。该版本用于观察首次响应，不保证克服静摩擦。松开撤桥，完成显示 DONE，重新启动必须复位并重新选轮。共享 STBY 使其他三轮在脉冲中为短刹。发生意外动作、限流、异常声音、发热、复位或无反馈时立即断电排查，不反复尝试。

串口 115200 8N1。PULSE 行依次为时间、轮位、状态、软件占空比、STBY、原始计数。V2 的授权位是遥控许可，维持 0。单相 LB 只测幅值。定时关桥依赖 MCU 时钟与中断，不能覆盖功率器件损坏。无 APP、舵机或连续运行许可。构建使用 cmake --preset MotorPulse 和 cmake --build --preset MotorPulse。

## MotorDeadzone 固定占空比启动测试

使用 `MotorDeadzone` 预设，仍由 SW2 控制单轮，每次复位可点动一次。保持电池和舵机断开，车身稳固架空，使用台架限流电源。初始试验沿用 12 V / 1 A 设定，观察电源是否进入 CC。整板电流读数无法验证单桥峰值。

- 烧录后核对 OLED 顶行显示 `FIXED 0 PCT 80 MS`，脱离调试器，等 IMU 就绪和 `READY`。
- 短按 SW2 50 至 450 ms 选轮。LF、RF、LB、RB 的起始档位依次 7%、5%、6%、12%。右前 4% 两次仅有微动，因此从 5% 继续测量。
- 如需调整，按住约 0.7 秒后松开，每次加 1 个百分点，20% 后回到 1%。选轮和每次调整后等 `READY`，10 秒内按住约 1.3 秒触发。固定输出最多 80 ms，松手提前关桥。完成显示 `DONE`。
- 串口 `FIXED` 行记录目标档位和时长，`PULSE` 行记录实际下发的档位、STBY 和编码器累计计数。比较开桥前、关桥时和完全停稳后的计数，结合轮顶方向和电源状态，判定在该档位是否起转。
- 每个候选值须从静止开始复测。仅关桥后发生计数变化，或只出现单个孤立边沿时，暂不计为稳定起转。空载正向结果用于估计同工况启动门槛。反向、负载和速度闭环属于另行验证的工况。

## MotorPreview 无动力按键验证

使用 MotorPreview 预设。仅在 IMU 就绪且无故障时接受操作。短按 SW2 40 至 499 ms 切换 LF、RF、LB、RB。长按 800 ms 后模拟占空比升至 15%，松开或模拟满 1 秒即归零，需释放按键才能再次操作。SIM 数字不写入驱动，STBY 保持 0。计数和转速来自实际编码器。串口 SIM 行依次记录时间、轮位、状态、模拟百分比和 STBY。

## 比赛与台架交付

HEX 目录固定保留 Current.hex 和 Ultimate.hex。Current 使用 MotorLoop 预设，SW2 选择 LF、RF、RB，单轮目标 30 RPM，上限 20%，最长 3 秒，松手撤驱。Ultimate 使用 Ultimate 预设，是 Race 模式。左后轮读取 TIM4 PB7 的 B 相，测量转速幅值，使用实测前馈参数控制。方向由混控请求和换向互锁管理。其余三轮使用带方向的 PI 轮速环。电机极性按 LF、RF、LB、RB 为 +1、−1、+1、−1，计数为 1773、1759、443、1768，每圈数来自手转复核。

默认构建的 Ultimate 供诊断使用。实际比赛输出需要加载本车密钥与已标定并启用的车辆配置。先用 PD 进行底盘联调。更换负载、轮速环参数或限幅后，重新辨识并复核 LQR 增益。混控假设轮径和传动比相同、滚子为标准 X 布局。默认参数未标定完成。

## 构建

在本目录运行 PowerShell。需要 Arm GNU、Ninja、CMake 3.22 以上及 Python 3。每次完整构建都运行图像审计，核对向量、HEX 记录和 BIN 内容，输出在 `build/<预设>/`，包括 `DriverBoard.elf`、`DriverBoard.map`、`DriverBoard.hex`、`DriverBoard.bin`、`SHA256SUMS`。任何检查失败时均不要使用该目录里遗留的产物。

~~~powershell
cmake --preset Monitor
cmake --build --preset Monitor
~~~

| 预设 | APP 模式 | 可用条件与行为 |
|---|---|---|
| Monitor、Debug、Release | 0 | 有密钥可握手、读状态、验证配置。编译时排除运行输出。 |
| Bench | 2 | 仅在单车配置允许输出后运行。台架许可 60 秒，单次单轮正向点动不超过 3 秒、15% PWM。无比赛许可。 |
| Race | 1 | 需单车允许输出、有效的实测轮速参数和所选航向增益。比赛许可固定 600 秒。拒绝台架点动。 |

Bench、Race 都支持无比赛许可、锁定停稳后的单路试动，最长 1 秒。二者的输出仍受传感器、故障和通信条件约束。调试器连接启动时不允许输出。模式由构建决定。

## 单车 Monitor 与密钥

1. 只在受控电脑上运行。脚本只写入新文件，拒绝覆盖。首次生成后，同一辆车的不同模式使用同一密钥。使用受保护的独立目录保管文件，限制 Windows 访问权限，避免同步或加入版本库。
2. 本例把目录建在用户主目录，构建区与公共镜像分开。密钥文件是一行 32 个十六进制字符。脚本将其解码为 16 字节，拒绝指南测试密钥和重复单字节的常量密钥。请通过可信方式在 APP 的车辆连接页输入同一串字符。不要把它当作热点密码或蓝牙 PIN。
3. 包含密钥的头文件、对象、镜像及备份都按私有材料保管。换车、遗失手机或更换持有人时轮换。构建只引用文件路径，不在命令行、诊断或文档中填写密钥值。

~~~powershell
$car = Join-Path $HOME 'PCB3-private/car01'
New-Item -ItemType Directory -Path $car -Force
$key = Join-Path $car 'vehicle.pcb3key'
python tools/provision.py --new $key
cmake --preset Monitor -B build/private-monitor "-DDRIVERBOARD_KEY_FILE=$key"
cmake --build build/private-monitor
~~~

要重新使用已有密钥，跳过生成步骤。确认负载隔离、上电状态与供电保护条件后开展现场核查。手机发起 HELLO，POLL 获得锁定控制权，停稳后同步 CONFIG。用 APP 和诊断口核对配置版本、CRC32 与模式。Monitor 可检验基础 PD 配置，LQR 缺失时拒绝该选项。未安装 IMU、读数失效或校零失败会进入故障态。

## 单车测试与配置

将 [Defaults/vehicle.hpp](Defaults/vehicle.hpp) 复制到每车私有配置目录，按[标定说明](tools/运动标定.md)填写。该文件的 `vehicleApproved=false` 默认禁止输出。实际允许范围由物理断能、独立限流、支撑、波形及机构校核结果确定。只有确认对应工况允许输出后才在私有文件里开启。台架和比赛可使用不同目录。构建形式如下，`$car` 和 `$key` 沿用上文，私有目录中应有已核对的 `vehicle.hpp`。

~~~powershell
cmake --preset Bench -B build/private-bench "-DDRIVERBOARD_KEY_FILE=$key" "-DDRIVERBOARD_CALIBRATION_DIR=$car"
cmake --build build/private-bench
~~~

Race 将上述两处 `private-bench` 改为 `private-race`，预设改为 `Race`。该模式还要求 `t.calibrated` 和完整的正反向前馈、PI、斜率、换向与航向参数。增益无效时 CONFIG 返回 4，保留旧参数。禁止从 Tests 复制模拟参数。单车实际配置和增益尚未取得。

### 执行器

| 轮位 | TIM1 通道及引脚 | IN1 / IN2 | 编码器 |
|---|---|---|---|
| 左前 LF | CH1 PA8 | PD0 / PD1 | TIM2 PA15/PB3，32 位 |
| 右前 RF | CH2 PA9 | PD2 / PD3 | TIM3 PB4/PB5，16 位 |
| 左后 LB | CH3 PA10 | PD4 / PD5 | TIM4 PB6/PB7，16 位 |
| 右后 RB | CH4 PA11 | PD6 / PD7 | TIM5 PA0/PA1，32 位 |

20 ms 采样，按实际间隔测速。正方向为前、右、顺时针。四轮统一归一化。Ultimate 的左后轮采用单相测速与前馈输出，其余三轮独立闭环。换向先撤驱，满足低速样本和时间门槛才升速。PA12 同时控制 U3/U4 的 STBY。全零和全车停机撤桥。其余轮运行时，零目标轮使用 IN1/IN2 同高的短刹模式，见[东芝 H-SW 表第 4 页](https://toshiba.semicon-storage.com/info/datasheet_en_20141001.pdf?did=10660#page=4)。短刹电流、滑行及回灌必须分别实测。

TIM8 为 50 Hz、1 µs 分辨率。PC6/H1、PC7/H3、PC8/H4 暂对应升降、转盘、夹爪，实物线束待核对。`vehicleServoLimits` 两行数组分别是三路物理脉宽下限和上限，单位 µs。默认 500–2500 只是电气换算区间。按机构实测收窄，APP 配置按反向和限速换算后两端都必须落在该区间。

- 冷启动无脉冲。连续轴收到非零运动或显式试动才启用。普通停车让已经启用的连续轴回到各自中位。夹爪角度 0 有效，255 保持。TIM8 更新前，回执显示上次生效的脉宽对应角度，未知值为 255。普通停止撤销还未生效的角度，硬件故障关闭全部脉冲。寄存器更新不证明夹爪已到位或能保持负载。
- 试动先卸载逐路验证。中位或反向变动会改变当前物理输出时拒绝配置，需隔离负载后重新校准。组合动作每步 100–3000 ms，收到匹配完成标记再进下一步，同一步重复输入不重启计时。手动帧取消动作并接管。
- 使用 PB8/PB9 的 I²C1，IMU 地址为 `0x68`，OLED 为 `0x3C`。从 IMU 寄存器 `0x75` 读取 WHO_AM_I。ID 为 `0x68` 时按 MPU6050 配置，为 `0x70` 时按 MPU6500 配置并额外读写 `0x1D`。其他 ID 拒绝初始化。保持静止完成 100 个样本校零。默认假设模块 +Z 朝上，顺时针应读正值，实测后确定 `vehicleGyroSign`。陀螺每约 10 ms 读一次。I²C 已完成的事务按采样时间判断新鲜度；硬件连续忙超过 25 ms 才中止事务。显示分块发送。PC12/SW2 只翻页，长按不重复，SW1 复位。

### 链路和保护

USART2 PA2/PA3 接 C3，115200。UART4 PC10/PC11 接 HC-05，9600。均为 8N1。PE5 默认高表示已连接，核对 STATE 实测极性，低有效时构建选 `-DDRIVERBOARD_BT_HIGH=OFF`。蓝牙手机收到新应答才发下一帧，失联不会靠旧状态续期。PE5 拉低立即撤输出，持续 40 ms 再释放蓝牙会话。跨端场景见[互测说明](Tests/android/README.md)。实际延时还包括调度和排队。

- 上电先关桥。开启比赛后仍锁定，需单独解锁，第一帧 INPUT 前无运动。收到 STOP 时撤桥、清积分与动作，保留比赛倒计时。RELEASE 和所有者掉线释放会话。运动租约或试动到期只暂停运动。重连需重新取得控制权并手动解锁。END、到期、硬件故障或主控复位撤销比赛许可。
- 非 HELLO 请求仍须回显本会话已签发的 tick，帧龄达到 220 ms 即丢弃。主控接受 UNLOCK、INPUT、TRIAL、JOG 后从本地时刻起算 700 ms 运动租约。POLL 只维持会话。运动到期立即撤桥并撤销运动许可。已启用的连续舵机回中，夹爪继续输出最后生效的脉宽。1500 ms 无有效 owner 帧才释放会话。试动超时后，锁定停稳时的 POLL 或显式 STOP 允许再次试动。
- 单次已认证的错误输入先撤输出，连续三次取消解锁。UART 错误丢弃到下一分隔符，当前 owner 出错立即撤输出，第八次未经成功命令打断的 UART 错误释放会话。恢复运动要求车端接受新指令。Android 在收到状态前暂停，必要时使用同一会话 HELLO 取得新 tick，随后由操作者解锁。
- 编码器采样 60 ms 超期，单次超期或越界丢弃采样并关输出，连续三次确认故障。用异常处的原始计数作为新基准能让下一拍独立判定。前台 70 ms 撤输出，220 ms 锁存。TIM7 按 1 ms 监督，按 DWT 周期补齐中断丢拍的时间。单次间隔超过 10 ms 撤输出，连续三次超 10 ms 或单次超 20 ms 锁存。IWDG 在 32 kHz 名义 LSI 下约 450 ms。看门狗复位后启动诊断，锁存 Reset，需现场检查后按 NRST。
- Power、Imu、Deadline、Encoder、Reversal 在输出关闭、采样健康、静止且 500 ms 无异常后允许 CLEAR。CLEAR 回到锁定待机。Pins、Servo、Clock、Reset、Init 保留本地处理。软件时限不包含机械滑行。PVD 第一次拉低立即关闭两组输出，持续 3 ms 才锁存 Power。
- 首发信息保留在 RAM。电源预警或 IMU 故障解除、稳定至少 500 ms 且锁定停稳后，APP 可以确认 CLEAR。其余硬件故障需断能排查并现场复位。看门狗复位停在早期关桥循环，串口及 OLED 不启动。清错或重启不会恢复许可。
- USART3 PD8/PD9 接 CH340C，115200 8N1，输出诊断，只识别下述在线标记。每行 `V2` 后依次为模式、毫秒、来源、故障位、首发位、STBY、有密钥、允许输出、IMU 就绪、配置有效、解锁、比赛秒数、台架许可、四路 PWM、四路 RPM、四个累计计数、复位标志、最近租约 tick、首发时刻。每个有效采样另输出 `Y` 行。故障位见 [motion.hpp](App/motion.hpp)，与 APP 单一主故障码分开。

## 离线复测

~~~powershell
python tools/check_driverboard.py
cmake -S Tests -B build/host -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ '-DCMAKE_C_FLAGS=-B"C:/Program Files/mingw64/bin/"' '-DCMAKE_CXX_FLAGS=-B"C:/Program Files/mingw64/bin/"' '-DCMAKE_EXE_LINKER_FLAGS=-static'
cmake --build build/host
ctest --test-dir build/host --output-on-failure
python Tests/android/run.py
~~~

最后一项使用相邻 Android 工程编译的真实 Kotlin 类，需要 JDK 21 与 Kotlin 标准库。平台参数按本机 MinGW 设置。CubeMX 保留现有 `DriverBoard_EarlySafe`、`DriverBoard_Init` 和 `DriverBoard_Poll` 入口。TIM7、PVD、IWDG、RNG、DWT 与 I²C 中断在 App 管理。重新生成后复核强中断入口、时钟、串口 IRQ、CMake 源文件和审计结果。未验证 CubeMX 无差异再生成。
