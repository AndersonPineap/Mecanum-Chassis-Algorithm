# DriverBoard · 从 Monitor 读懂 STM32 的 App

> 2026-12-23 源码已拆分为 `app/platform/control/session/motion/output/watch/commit/link/serial_port/i2c_bus/imu_step/oled` 等模块。本文部分函数链接仍指向拆分前文件；最新结构与讲解顺序请先看 [代码导读](代码导读.md)。

这里的 App 是 STM32 上的 C++ 应用层。Android 手机工程单独存放。下文按调试时会遇到的问题分组，函数名链接指向当前源码行。若阅读器不支持行号跳转，打开文件后搜索函数名即可。

## 先看板子有没有跑起来

交付版 `DriverBoard-Monitor-HSI.hex` 只做本地诊断。当前固件使用内部 HSI，OLED 顶行有 HSI 字样。保持电机和舵机负载断开，烧录校验完成后让芯片复位并运行。用 CH340C 对应的串口看 USART3（PD8/PD9），115200、8 数据位、无校验、1 停止位，文本模式。无需发任何命令。

| 观察项 | 怎么读 |
|---|---|
| 每约 100 ms 一条 `V2,MONITOR,...` | 第 3 列毫秒数持续递增，说明主循环在运行并发送诊断。烧录器的 Verify 只校验写入内容。 |
| 第 5、6 列 | 当前锁存的故障位、第一批故障位。串口用十进制，OLED 用十六进制。多个故障可叠加，见 [Fault](App/motion.hpp#L10)。 |
| 第 7、8、9 列 | STBY 引脚读回值、有无单车密钥、是否允许输出。本地交付版预期为 `0,0,0`。OLED 首页显示 `NO KEY`、`OUTPUTS INHIBITED`。 |
| 第 10 列 | IMU 就绪标志。让板子静置，按 SW2 切到第 3 页看校零进度。只出现 IMU 故障时，串口为 2048，OLED 为 `FAULT 00000800`。先检查 IMU 是否安装、能否通信和完成校零。 |
| 第 15–18、19–22、23–26 列 | 四轮指令、转速、累计计数，顺序均为左前、右前、左后、右后。Monitor 指令应为零。编码器具备工作条件时，手转一只轮子可观察对应计数变化。每圈计数尚待实测，转速暂作参考。 |
| `Y` 行 | 正常无故障采样时约每 20 ms 输出。依次为毫秒数、转向指令乘 100、陀螺仪角速度乘 100。这里没有绝对航向角。故障时仍可有 V2 行。 |

OLED 第 1 页看锁定和输出状态，第 2 页看四轮，第 3 页看传感器。第三页校零完成后显示 `MPU6050 OK` 或 `MPU6500 OK`。屏幕与 IMU 共用 I2C1。屏幕无显示时先独立看串口。两处均无信息时，先核对串口和运行状态，再看程序能否到达 [DriverBoard_Init](App/board.cpp#L108) 与 [DriverBoard_Poll](App/board.cpp#L148)。看门狗异常复位会在 [DriverBoard_EarlySafe](App/power.cpp#L147) 提前停住。调试器连接会影响看门狗启用条件。

[完整串口字段及版本说明](README.md#L85) · [电脑模拟车](../RemoteTests/car.py) · [模拟车测试](../RemoteTests/test_car.py)。RemoteTests 在电脑上模拟协议，不参与固件编译。STM32/Tests 才是本工程的测试目录。

## 程序从哪里开始

[main.c](Core/Src/main.c#L72) 先调用 DriverBoard_EarlySafe，再调用 HAL_Init、SystemClock_Config 和一组 MX_…_Init。外设准备好后调用一次 DriverBoard_Init，随后在 while 循环里反复调用 DriverBoard_Poll。

- **看手转车轮怎么变成屏幕上的数字**　[measure](App/board.cpp#L12) 读硬件 → [Controller::measure](App/control.cpp#L88) 接收采样并处理错误 → [Motion::sample](App/motion.cpp#L165) 算转速 → [compose](App/panel.cpp#L229) 和 [report](App/serial.cpp#L178) 分别显示和打印。
- **看手机指令怎样到达执行器**　有密钥时，[receive](App/serial.cpp#L99) 收帧 → [handle](App/control.cpp#L216) 核对会话 → [apply](App/control.cpp#L150) 判断权限 → [input](App/control.cpp#L98) 更新目标。底盘按采样周期计算四轮指令，舵机按输入换算脉宽。最后由 [commit](App/power.cpp#L252) 决定能否写硬件。Monitor 在编译时排除了使能输出的分支。

## 哪些函数来自 HAL

`App/` 内没有覆盖任何 HAL 弱函数。下方各表均为项目自定义实现，标有「中断入口」的 4 个名字由芯片启动文件规定。头文件中的声明只告诉编译器函数叫什么、需要什么参数。带函数体的定义才说明它具体做什么。`Controller::stop` 表示 Controller 类里的 stop。

| 在代码中看到的写法 | 来源和含义 |
|---|---|
| `extern "C" void DriverBoard_Init()` | 项目自定义。extern "C" 让 C 文件和启动代码能按原名找到 C++ 函数。 |
| `PVD_IRQHandler`、`TIM7_IRQHandler`、`I2C1_EV_IRQHandler`、`I2C1_ER_IRQHandler` | 启动文件为 [PVD](startup_stm32f407xx.s#L270)、[TIM7](startup_stm32f407xx.s#L432)、[I2C1 事件](startup_stm32f407xx.s#L360)、[I2C1 错误](startup_stm32f407xx.s#L363) 留有弱入口。项目定义同名函数后，中断就进入项目实现。 |
| `HAL_TIM_Encoder_Start`、`HAL_GetTick`、`HAL_I2C_EV_IRQHandler` | 调用 HAL 已有函数。注意 I2C1_EV_IRQHandler 是项目中断入口，它内部再调用 HAL_I2C_EV_IRQHandler。 |
| `__HAL_RCC_TIM7_CLK_ENABLE()`、`__disable_irq()`、`TIM1->CCR1` | 分别是 HAL 宏、CMSIS 内核操作、外设寄存器访问。 |
| `HAL_MspInit` 等 | HAL 提供带有 __weak 标志的默认实现，链接时优先选用工程提供的同名实现。MSP 负责外设使用的时钟、引脚和中断等底层资源。 |

### 真正覆盖 HAL 默认实现的地方

| HAL 库里的默认实现 | 工程中的实现 | 用途 |
|---|---|---|
| [HAL_MspInit](Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c#L219) | [stm32f4xx_hal_msp.c](Core/Src/stm32f4xx_hal_msp.c#L63) | 全局底层初始化。 |
| [HAL_I2C_MspInit](Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_i2c.c#L606) | [初始化](Core/Src/i2c.c#L59) / [HAL_I2C_MspDeInit](Core/Src/i2c.c#L89) | 为 I2C 配置或释放资源。 |
| [HAL_UART_MspInit](Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_uart.c#L715) | [初始化](Core/Src/usart.c#L118) / [HAL_UART_MspDeInit](Core/Src/usart.c#L205) | 为三路串口配置或释放资源。 |
| [HAL_TIM_Base_MspInit](Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_tim.c#L369) | [初始化](Core/Src/tim.c#L371) / [HAL_TIM_Base_MspDeInit](Core/Src/tim.c#L560) | 管理 TIM1、TIM8 时钟。 |
| [HAL_TIM_Encoder_MspInit](Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_tim.c#L3179) | [初始化](Core/Src/tim.c#L398) / [HAL_TIM_Encoder_MspDeInit](Core/Src/tim.c#L587) | 管理 TIM2–5 编码器时钟与引脚。 |

[HAL_TIM_MspPostInit](Core/Src/tim.c#L507) 是 CubeMX 生成的 PWM 引脚配置辅助函数。串口的 [USART2](Core/Src/stm32f4xx_it.c#L226)、[UART4](Core/Src/stm32f4xx_it.c#L258)、[USART3](Core/Src/stm32f4xx_it.c#L242) 中断入口直接调用 DriverBoard_SerialIRQ 后返回。下方保留的 HAL_UART_IRQHandler 在这条路径上执行不到。查接收问题应跟进 DriverBoard_SerialIRQ，无需找 HAL_UART_RxCpltCallback。

## App 逐文件索引

以下按功能分组。每个函数列在其实现所在的文件中。头文件中只有声明的函数可在配套的 cpp 表中查找。

### 1. [DriverBoard.h](App/DriverBoard.h)　C 调用 C++ 的五个入口

这五行都是项目自己声明的接口。点击名称可跳到函数体。

| 函数 | 功能 |
|---|---|
| [`DriverBoard_EarlySafe()`](App/power.cpp#L147) | 复位后尽早关驱动，记录复位原因。 |
| [`DriverBoard_Init()`](App/board.cpp#L108) | 在 CubeMX 初始化之后启动小车应用。 |
| [`DriverBoard_Poll()`](App/board.cpp#L148) | 主循环每转一圈就执行一次。 |
| [`DriverBoard_SerialIRQ()`](App/serial.cpp#L71) | 三路串口共用的收发处理函数。 |
| [`DriverBoard_Fatal()`](App/power.cpp#L156) | 严重错误时关闭输出，停在原地等待检查。 |

### 2. [hardware.hpp](App/hardware.hpp)　读引脚和保护共享数据

后半部分声明各文件共用的硬件函数与毫秒计数 ms。ms 由 TIM7 中断累加。

| 函数 | 功能 |
|---|---|
| [`Guard()`](App/hardware.hpp#L8) | 进入一小段不可被普通中断打断的代码时，保存原中断状态并屏蔽中断。 |
| [`~Guard()`](App/hardware.hpp#L9) | 离开作用域时恢复原状态。下一行禁止复制 Guard，避免重复恢复。 |
| [`pressed()`](App/hardware.hpp#L12) | 读 PC12，低电平表示 SW2 按下。 |
| [`bluetooth()`](App/hardware.hpp#L13) | 读 PE5，结合配置的有效电平判断 HC-05 连接状态。 |
| [`debugging()`](App/hardware.hpp#L14) | 从内核寄存器检查调试器是否启用。 |
| [`brownout()`](App/hardware.hpp#L15) | 读取主控供电电压检测标志。它无法测量电机电源电压。 |
| [`stby()`](App/hardware.hpp#L16) | 读回 PA12 的实际逻辑电平，用于核对驱动使能。 |
| [`clockReady()`](App/hardware.hpp#L38) | 核对 HSI 和 PLL 是否就绪、系统时钟和总线分频是否符合预期。不能测出实际频偏。 |

### 3. [board.cpp](App/board.cpp)　每一轮主循环做什么

先看 DriverBoard_Init 和 DriverBoard_Poll，再按需要进入其他函数。

| 函数 | 功能 |
|---|---|
| [`measure()`](App/board.cpp#L12) | 约每 20 ms 检查 TIM2–5，读计数并求增量，交给控制器。无故障时发 Y 行。 |
| [`button()`](App/board.cpp#L31) | 对 SW2 做 30 ms 消抖，每次有效按下切一页，三页循环。按键只管翻页。 |
| [`refill()`](App/board.cpp#L43) | 从芯片随机数发生器取值，检查硬件错误、重复值与等待超时。 |
| [`challenge()`](App/board.cpp#L59) | 取走一个随机数供通信握手使用，取后清空。 |
| [`DriverBoard_Init()`](App/board.cpp#L108) | 启动保护，读取车辆参数，检查时钟、复位原因和配置，启动四路编码器及串口。 |
| [`DriverBoard_Poll()`](App/board.cpp#L148) | 同步中断事件，处理 IMU、超时、轮速、按键和收包，检查输出，刷新面板、打印诊断并检查主循环进度。 |

### 4. [serial.cpp](App/serial.cpp)　三路串口

内部数组下标 0 是 USART2 接 ESP32-C3，1 是 UART4 接 HC-05，2 是 USART3 接 CH340C。协议中的控制来源另用 1 表示 Wi-Fi、2 表示蓝牙。

| 函数 | 功能 |
|---|---|
| [`send()`](App/serial.cpp#L22) | 将完整数据放入发送队列，启用发送中断。空间不足时返回失败。 |
| [`collect()`](App/serial.cpp#L36) | 从接收队列拼出完整的 48 字节帧，解码后放入待处理列表。 |
| [`startSerial()`](App/serial.cpp#L57) | 读取是否有单车密钥，清串口状态。只有带密钥时才打开两路遥控接收中断。 |
| [`DriverBoard_SerialIRQ()`](App/serial.cpp#L71) | 遥控链路收发字节，接收异常时通知链路丢失。USART3 只输出诊断。 |
| [`discardInput()`](App/serial.cpp#L90) | 清掉一路或两路尚未处理的数据，避免旧命令生效。 |
| [`receive()`](App/serial.cpp#L99) | 处理蓝牙断连，汇总两路命令，优先处理停车等指令，调用控制器并回复。无密钥直接返回。 |
| [`reportYaw()`](App/serial.cpp#L172) | 生成 Y 行，打印转向指令和实测角速度。 |
| [`report()`](App/serial.cpp#L178) | 每约 100 ms 生成 V2 状态行，每约 500 ms 发送 CAL 校零进度、BUS 启动总线记录。查串口字段顺序先看这里。 |

### 5. [panel.cpp](App/panel.cpp)　屏幕、传感器总线、蜂鸣器与指示灯

I2C1 上的 IMU 与 OLED 轮流通信。前者读原始数据，后者分块刷新。陀螺仪数据处理见 imu.hpp。

| 函数 | 功能 |
|---|---|
| [`I2C1_EV_IRQHandler()`](App/panel.cpp#L7) | 【中断入口】将 I2C1 正常传输事件交给 HAL_I2C_EV_IRQHandler。 |
| [`I2C1_ER_IRQHandler()`](App/panel.cpp#L8) | 【中断入口】调用 HAL_I2C_ER_IRQHandler，仍有错误时关闭相关传输中断。 |
| [`enableBusIrqs()`](App/panel.cpp#L30) | 设置并启用 I2C1 事件和错误中断。 |
| [`high()`](App/panel.cpp#L40) | 读取 SCL 或 SDA 引脚的实际电平。 |
| [`busPins()`](App/panel.cpp#L41) | 只切换 PB8 和 PB9 的开漏输出或 I²C 复用功能。 |
| [`prepareBus()`](App/panel.cpp#L50) | 首笔传输前检查总线。若数据线卡低则尝试时钟恢复，分次推进并记录结果。 |
| [`freeBus()`](App/panel.cpp#L118) | 检查当前任务、HAL 状态和总线忙标志，决定能否开始传输。 |
| [`retrySensor()`](App/panel.cpp#L123) | 将本轮 IMU 数据标为无效，等待后重新识别芯片。 |
| [`configSize()`](App/panel.cpp#L133) | 根据芯片 ID 决定连续读写的配置长度。MPU6050 用 4 字节，MPU6500 用 5 字节，包含额外的加速度计滤波配置。 |
| [`startSensor()`](App/panel.cpp#L134) | 按阶段识别、唤醒、配置、核对或读取 IMU。 |
| [`read()`](App/panel.cpp#L136) | startSensor 的局部函数，用 HAL 中断方式从寄存器读数据。 |
| [`write()`](App/panel.cpp#L139) | startSensor 的局部函数，用 HAL 中断方式写传感器配置。 |
| [`complete()`](App/panel.cpp#L154) | 检查上次传输的结果。超时尝试重新初始化 I2C，成功则进入下一步或把数据交给 observe。 |
| [`row()`](App/panel.cpp#L210) | 把一行文字转换成 OLED 显存中的像素。 |
| [`compose()`](App/panel.cpp#L229) | 根据页码生成状态、四轮或 IMU 页面。查屏幕上的英文提示看这里。 |
| [`screen()`](App/panel.cpp#L276) | 初始化 OLED 并将显存分块发送，减少单次占用总线的时间。 |
| [`send()`](App/panel.cpp#L281) | screen 内部给 OLED 发数据的局部函数，与串口 send 分开。 |
| [`pixel()`](App/panel.cpp#L308) | 通过 PA6 输出彩灯所需的信号。 |
| [`pollImu()`](App/panel.cpp#L329) | 每次主循环检查上次任务是否完成，到采样时间且总线空闲时启动下一次读写。 |
| [`panel()`](App/panel.cpp#L343) | 处理故障提示音、状态灯和 OLED 刷新。 |

#### [indicators.hpp](App/indicators.hpp)　启动提示

`Indicators::update()` 在首次调用时启动一次四声提示，`chime()` 计算节奏，`breathe()` 持续计算绿色呼吸亮度。连接和故障状态均不改变灯声。

### 6. [imu.hpp](App/imu.hpp)　陀螺仪校零和角速度

ImuSensor 的实现都在这个头文件。它给出小车绕竖直轴转动的快慢，单位为度每秒。

| 函数 | 功能 |
|---|---|
| [`ImuSensor::ready()`](App/imu.hpp#L14) | 判断是否收够 100 个静止校零样本，且最近数据距今小于 100 ms，且最近一次读取未被判为异常。 |
| [`ImuSensor::failed()`](App/imu.hpp#L17) | 判断数据无效、校零后断流或上电满 3 秒还没准备好。明确的异常可提前报错。 |
| [`ImuSensor::rate()`](App/imu.hpp#L20) | 返回滤波后的角速度，顺时针为正。 |
| [`ImuSensor::bias()`](App/imu.hpp#L21) | 返回静止时测到的零偏。 |
| [`ImuSensor::stamp()`](App/imu.hpp#L22) | 返回最近一次有效采样时间。 |
| [`ImuSensor::progress()`](App/imu.hpp#L23) | 返回校零样本数，供 OLED 显示。 |
| [`ImuSensor::invalidate()`](App/imu.hpp#L25) | 清除校零和滤波状态，标记数据失效。 |
| [`ImuSensor::rejectReading()`](App/imu.hpp#L34) | 首次校零前丢弃当前进度，保留上电 3 秒截止时间。首次校零完成后立即使数据失效。 |
| [`ImuSensor::sample()`](App/imu.hpp#L40) | 检查时间间隔和原始值，静止时估计零偏，完成后扣除偏差、校正方向并滤波。 |
| [`ImuSensor::observe()`](App/imu.hpp#L71) | 检查 15 字节数据是否就绪、重复或异常。校零时结合加速度判断是否静止，再取 Z 轴数据。 |
| [`word()`](App/imu.hpp#L80) | observe 的局部函数，用高字节在前的顺序还原有符号传感器读数。 |

### 7. [wire.hpp](App/wire.hpp)　遥控数据包的格式

定义 Key（单车密钥）、Wire（48 字节串口帧）、Packet（解码后的命令和 16 字节载荷）。声明 decode、encode、configCrc，实现在 wire.cpp。CH340C 打印的 V2 文本有自己独立的格式。

### 8. [wire.cpp](App/wire.cpp)　打包、拆包和校验

帧校验用于发现数据传输错误。消息认证使用第三方 TinyCrypt 库。

| 函数 | 功能 |
|---|---|
| [`put32()`](App/wire.cpp#L14) | 将一个 32 位整数按低字节在前写入数据包。 |
| [`get32()`](App/wire.cpp#L17) | 按相同顺序读回整数。 |
| [`checksum()`](App/wire.cpp#L22) | 计算帧的 CRC16 校验值。 |
| [`authenticate()`](App/wire.cpp#L31) | 调用 TinyCrypt 计算消息认证值，供发送和接收时使用。 |
| [`stuff()`](App/wire.cpp#L40) | 用 COBS 编码，让零字节能明确标记帧结束。 |
| [`unstuff()`](App/wire.cpp#L53) | 去掉 COBS 编码，拒绝格式不合法的帧。 |
| [`encode()`](App/wire.cpp#L67) | 把内部 Packet 组装成可发送的 Wire。 |
| [`decode()`](App/wire.cpp#L83) | 拆帧并核对版本、来源、校验和认证信息，通过后交给控制器。 |
| [`configCrc()`](App/wire.cpp#L98) | 计算配置的 CRC32，便于手机核对主控保存的配置。 |

### 9. [control.hpp](App/control.hpp)　当前谁在控制车

定义模式 Mode、指令 Op、执行结果 Result、会话 Session、定时步骤 Step 和控制器 Controller。Controller 继承 Motion，因此能调用底盘算法。这里也声明了下一个文件中的控制函数。

| 函数 | 功能 |
|---|---|
| [`Step::id()`](App/control.hpp#L25) | 读取当前定时动作的编号。 |
| [`Step::duration()`](App/control.hpp#L26) | 读取当前步骤持续的毫秒数。 |
| [`Controller::busy()`](App/control.hpp#L53) | 判断是否正在进行舵机试动或单轮点动。 |
| [`Controller::leased()`](App/control.hpp#L54) | 判断当前是否解锁或正在试动，这两种状态需要持续收到有效控制信息。 |
| [`Controller::stopped()`](App/control.hpp#L55) | 根据连续三次低增量采样、四轮指令全零且没有试动判断停稳。判断依赖编码器工作正常。 |
| [`Controller::lockedStill()`](App/control.hpp#L56) | 同时要求已经上锁和判定停稳。 |
| [`Controller::mine()`](App/control.hpp#L57) | 检查命令的来源和会话编号是否属于当前控制者。 |

### 10. [control.cpp](App/control.cpp)　命令能否执行、何时停车

这层处理操作规则。轮子各转多快由 motion.cpp 计算，允许写什么硬件由 power.cpp 最后检查。

| 函数 | 功能 |
|---|---|
| [`zero()`](App/control.cpp#L7) | 检查消息中保留的字节是否都为零。 |
| [`put()`](App/control.cpp#L11) | 将指定长度的数字按低字节在前写入回复。 |
| [`mainFault()`](App/control.cpp#L14) | 多个故障同时发生时，选出给手机显示的主故障码。 |
| [`Session::fresh()`](App/control.cpp#L24) | 检查会话、随机数、递增序号和主控发过的时间戳，过期或重复的命令不能通过。 |
| [`Session::remember()`](App/control.cpp#L30) | 循环保存最近 32 个应答时间戳，供后续命令核对。 |
| [`Controller::raceSeconds()`](App/control.cpp#L35) | 计算比赛剩余秒数，零头向上取整。 |
| [`Controller::clearable()`](App/control.cpp#L38) | 仅允许符合条件的供电或 IMU 故障远程清除，要求锁定停稳、IMU 就绪且距上次异常至少 500 ms。 |
| [`Controller::stop()`](App/control.cpp#L43) | 清底盘指令并锁车，结束动作，已启用的连续舵机回中，夹爪保持。 |
| [`Controller::disconnect()`](App/control.cpp#L52) | 清理指定链路的会话。若它持有控制权则停车、释放控制权并取消台架许可。 |
| [`Controller::trip()`](App/control.cpp#L62) | 保存首次故障的时间与轮速等现场数据，锁存故障，终止动作并清空舵机指令。 |
| [`Controller::tick()`](App/control.cpp#L73) | 检查 IMU、控制者超时、700 ms 本地运动租约、试动时限和比赛计时。定时步骤结束时连续舵机回中。 |
| [`Controller::measure()`](App/control.cpp#L88) | 调用 Motion::sample，失败时记录故障和发生前的指令。 |
| [`Controller::input()`](App/control.cpp#L98) | 核对摇杆、舵机和定时步骤，更新底盘与舵机目标。重复步骤不会重新开始计时。 |
| [`Controller::test()`](App/control.cpp#L131) | 处理舵机试动和单轮点动的范围、互斥和开始时间。 |
| [`Controller::apply()`](App/control.cpp#L150) | 根据指令、模式、控制权、锁定状态和故障决定是否执行。Monitor 在这里拒绝运动操作。 |
| [`Controller::priority()`](App/control.cpp#L207) | 识别同一批请求里需要优先处理的停车或手动控制命令。 |
| [`Controller::handle()`](App/control.cpp#L216) | 处理握手、会话与序号检查，调用 apply 并形成回复。 |
| [`Controller::status()`](App/control.cpp#L255) | 将当前状态写入发给手机的应答。 |

### 11. [motion.hpp](App/motion.hpp)　四轮数据和标定参数

Wheels 按左前 LF、右前 RF、左后 LB、右后 RB 排列。Fault 列出各故障对应的数值。FeedForward、WheelGains、HeadingGains 和 Tuning 保存控制参数。delta、Tuning 和 Motion 的函数实现见 motion.cpp。

### 12. [motion.cpp](App/motion.cpp)　麦克纳姆轮如何分配转速

前进、右移、顺时针分别取正。假设只给右移指令、没有航向修正，四轮目标符号依次为正、负、负、正。实际引脚方向还取决于每轮电机极性。

| 函数 | 功能 |
|---|---|
| [`positive()`](App/motion.cpp#L10) | 验证参数为有限正数。 |
| [`polarity()`](App/motion.cpp#L11) | 检查方向标记是否为 +1 或 −1。 |
| [`validFeed()`](App/motion.cpp#L12) | 检查起步占空比和随转速增长的前馈参数。 |
| [`delta()`](App/motion.cpp#L17) | 计算两次编码器读数之差，处理 16 位或 32 位计数器越界回绕。 |
| [`Tuning::sensorsValid()`](App/motion.cpp#L23) | 检查四轮方向、每圈计数和单位时间内的合理计数范围。 |
| [`Tuning::valid()`](App/motion.cpp#L31) | 核对标定状态、最高转速、占空比、换向等待、每轮控制和航向参数。 |
| [`Motion::resetHeading()`](App/motion.cpp#L50) | 清掉累计航向误差、修正量和计时。 |
| [`Motion::stop()`](App/motion.cpp#L54) | 清空速度目标、驱动量和控制积分，保留换向保护所需的历史方向。 |
| [`Motion::command()`](App/motion.cpp#L68) | 限制并记住前进、右移、转向指令与速度上限。 |
| [`Motion::jog()`](App/motion.cpp#L78) | 选择编号 1 至 4 的一只轮做点动，编号无效则停止。 |
| [`Motion::targets()`](App/motion.cpp#L84) | 将三个方向的指令混合成四轮目标。直行或平移时可加航向修正，目标超限时按比例一起缩小。 |
| [`Motion::update()`](App/motion.cpp#L117) | 逐轮计算输出。先估计所需占空比，再用转速误差做 PI 修正，限制变化速度并在反转前等待停稳。 |
| [`Motion::sample()`](App/motion.cpp#L165) | 由计数增量和采样时间算 RPM，检查异常计数与响应，再计算目标和各轮输出，更新停稳判断。 |
| [`reject()`](App/motion.cpp#L166) | sample 内的局部函数，遇到异常就清底盘指令、重置停稳判断并返回原因。 |

### 13. [servo.hpp](App/servo.hpp)　两路连续旋转舵机和一路夹爪

前两路用速度和方向控制，第三路给定夹爪角度。这里只计算脉宽，单位为微秒。实际写 TIM8 的位置见 power.cpp。脉宽 0 表示通道未启用。

| 函数 | 功能 |
|---|---|
| [`word()`](App/servo.hpp#L8) | 把低字节在前的两个字节合成 16 位数字。 |
| [`signedByte()`](App/servo.hpp#L11) | 把单字节还原成带正负号的指令。 |
| [`Servos::valid()`](App/servo.hpp#L17) | 检查配置版本、反向标记、中位脉宽、限速和夹爪角度范围等。 |
| [`Servos::angle()`](App/servo.hpp#L24) | 按方向设定把夹爪角度换算为脉宽。 |
| [`Servos::compatible()`](App/servo.hpp#L28) | 检查换配置是否会改变当前保持的脉宽，避免突然动作。 |
| [`Servos::axis()`](App/servo.hpp#L32) | 把连续舵机的速度指令结合中位、反向标记和限速换算为脉宽。 |
| [`Servos::claw()`](App/servo.hpp#L39) | 更新夹爪目标角度与脉宽。255 表示保持，0 是一个角度值。 |
| [`Servos::neutral()`](App/servo.hpp#L45) | 将已启用的连续旋转舵机调回中位，保留夹爪指令。 |
| [`ServoLimits::accepts()`](App/servo.hpp#L54) | 计算三个通道的极端脉宽，核对是否在本车允许的范围内。 |

### 14. [drive.hpp](App/drive.hpp)　把控制结果整理成硬件能用的数据

Frame 整理本次四轮输出，Watch 给 TIM7 中断保留一份完整的状态和时间，避免中断读到仅更新了一半的数据。

| 函数 | 功能 |
|---|---|
| [`Frame::prepare()`](App/drive.hpp#L8) | 将四轮带符号的占空比换算为方向引脚组合和 PWM 比较值。全零时请求待机。 |
| [`Frame::on()`](App/drive.hpp#L22) | 判断本次是否需要使能电机驱动。 |
| [`Frame::allows()`](App/drive.hpp#L23) | 检查前后两次输出，禁止某轮在两次都有功率时直接翻转方向。 |
| [`Watch::capture()`](App/drive.hpp#L38) | 保存控制者、时间限制、最近 IMU 采样和舵机中位等信息。 |
| [`Watch::lost()`](App/drive.hpp#L48) | 检查蓝牙断开、控制者超时、控制期限和试动期限。 |
| [`Watch::expired()`](App/drive.hpp#L52) | 判断比赛或台架许可是否到期。 |

### 15. [power.cpp](App/power.cpp)　启动、保护和最终输出

从 commit 看是否允许输出，从 TIM7_IRQHandler 看主循环来不及处理时如何检查超时。硬件读回只能检查部分引脚和寄存器，不能证明电机、舵机或机械结构已按指令动作。

| 函数 | 功能 |
|---|---|
| [`safePins()`](App/power.cpp#L24) | 尽早把 PA12 的 STBY 和 PD0–PD7 的方向引脚拉低。 |
| [`pwm()`](App/power.cpp#L33) | 把四路比较值写入 TIM1 的 CCR1–CCR4。 |
| [`bridgeOff()`](App/power.cpp#L37) | 拉低 STBY，关闭电机 PWM，清方向引脚和已应用的四轮指令。 |
| [`disableOutputs()`](App/power.cpp#L52) | 关闭电机与 TIM8 舵机输出，并清缓存和监控状态。 |
| [`servoChannels()`](App/power.cpp#L67) | 根据三路脉宽是否非零计算 TIM8 通道使能位。 |
| [`writeServos()`](App/power.cpp#L70) | 更新三路 TIM8 脉宽，按需保持已生效的夹爪指令。Monitor 编译时移除写输出的实现。 |
| [`bridgeAgrees()`](App/power.cpp#L103) | 读回 STBY、方向引脚和 TIM1 配置，与程序期望的状态比较。 |
| [`servoAgrees()`](App/power.cpp#L114) | 核对 TIM8 周期、使能状态和三路比较值。 |
| [`hazard()`](App/power.cpp#L121) | 检查电压、时钟、主循环进度、调试器、看门狗和 IMU 数据时效。 |
| [`watchInit()`](App/power.cpp#L129) | 配置独立看门狗，调试器启用时跳过。 |
| [`appliedGrip()`](App/power.cpp#L143) | 根据 TIM8 更新标志推断已生效的夹爪指令。没有实测夹爪角度反馈。 |
| [`DriverBoard_EarlySafe()`](App/power.cpp#L147) | 先设置引脚，再读取并清除复位标志。若为看门狗复位，在初始化串口之前停住。 |
| [`DriverBoard_Fatal()`](App/power.cpp#L156) | 严重错误时屏蔽中断、关闭输出并停在循环里。 |
| [`startProtection()`](App/power.cpp#L162) | 启动周期计数、电压检测和看门狗相关逻辑，配置 TIM7 每毫秒中断一次。 |
| [`emergency()`](App/power.cpp#L187) | 立即关闭输出，把故障原因暂存起来供主循环处理。 |
| [`linkLost()`](App/power.cpp#L192) | 若断开的是当前控制链路，立即关电机并处理舵机中位，再登记掉线事件。 |
| [`PVD_IRQHandler()`](App/power.cpp#L202) | 【中断入口】主控电压检测触发时调用 emergency 并清中断标志。 |
| [`TIM7_IRQHandler()`](App/power.cpp#L206) | 【中断入口】更新毫秒计数，检查主循环是否卡住、电压与动作是否超时，必要时立即处理输出。 |
| [`reconcile()`](App/power.cpp#L235) | 将中断暂存的故障、掉线和到期事件同步给控制器，并清理相关旧数据。 |
| [`commit()`](App/power.cpp#L252) | 写硬件前再次检查权限、超时、故障和读回状态。Monitor 若出现意外动作请求会报错。 |
| [`progress()`](App/power.cpp#L309) | 核对主循环、采样和计时是否持续推进，检查通过后才喂已启用的看门狗。 |
