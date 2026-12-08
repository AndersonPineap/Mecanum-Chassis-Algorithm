# Mecanum-Chassis-Algorithm
The Algorithm of 4-line Mecanums.

## 工程结构

- 仓库根目录是 STM32F407VET6 的 CubeMX + VS Code 工程。C++ 应用入口在 `App/`，CubeMX 配置在 `Algorithm.ioc`。
- `ESP32_C3/` 是 ESP32-C3-SuperMini 的独立 C++ 工程，使用 ESP-IDF **v6.1**。构建时从该 SDK 的官方示例目录引用 NimBLE BLE UART 组件。工程按 4 MB Flash 配置，使用 1500 KiB 的应用分区。
- ESP32-C3 的 BLE 和 Wi-Fi 经 USART2 接入 STM32。HC-05 走 STM32 的 UART4，CH340 走 USART3。

## ESP32-C3 编译与烧录

在 VS Code 打开 `ESP32_C3/` 并使用 ESP-IDF v6.1 终端。第一次构建时选择目标芯片。用 USB-C 数据线单独连接 SuperMini，将下列 `COMx` 替换为它对应的端口。

```powershell
idf.py set-target esp32c3
idf.py build
idf.py -p COMx flash monitor
```

启动日志会列出 `Mecanum-XXXX`、Wi-Fi 密码及 TCP 地址和端口。密码首次启动随机生成并存入 NVS，普通重启后继续使用。首次 BLE 配对的六位码也会显示在 USB 日志中，可在装车前完成配对。SuperMini 用主板 5 V 供电时，按板卡说明避免同时由 USB 供电。

## 单板验证

以下报文均以换行符 LF（`0A`）结尾。用 BLE 和 Wi-Fi 分别发送 `PING,42,ESP`，预期返回 `PONG,42,ESP`。这条指令在 ESP32-C3 本机应答。

- **BLE**。手机用 nRF Connect 连上 `Mecanum-XXXX`，按 USB 日志输入配对码。在 Nordic UART Service 中订阅通知特征 `6E400003-…`，再向写入特征 `6E400002-…` 写入十六进制 `50 49 4E 47 2C 34 32 2C 45 53 50 0A`。
- **Wi-Fi**。电脑连上 `Mecanum-XXXX`，用日志里的 TCP 地址和端口连接。默认地址为 `192.168.4.1`，端口为 `3333`。PowerShell 可以直接测试。

```powershell
$client = [Net.Sockets.TcpClient]::new('192.168.4.1', 3333)
$client.ReceiveTimeout = 2000
try {
    $stream = $client.GetStream()
    $bytes = [Text.Encoding]::ASCII.GetBytes("PING,42,ESP`n")
    $stream.Write($bytes, 0, $bytes.Length)
    $reader = [IO.StreamReader]::new($stream)
    $reader.ReadLine()
} finally {
    $client.Dispose()
}
```

ESP32-C3 同时启动 BLE 和 Wi-Fi SoftAP。首版按每次使用一路验证，SoftAP 客户端与 BLE 同时连接时的性能需要实测。

## 浏览器调试台

连接 SuperMini 的 Wi-Fi 热点后，在手机或电脑浏览器打开 **http://192.168.4.1/**页面由固件内置的 HTTP 服务器提供，启动日志也会打印访问地址。配合本版本 STM32 固件，页面可显示四路电机的 TIM1 寄存器占空比和方向、三路 TIM8 舵机比较值、STBY 状态及 ESP 与 STM32 串口的收发字节数和最近有效报文。舵机输出保持未启动。引脚表来自本仓库的 CubeMX 配置。

架空四轮后，勾选「启用点动」，从低占空比开始逐个确认轮位与正转方向，再测试前后、横移和旋转。当前为开环点动，正值表示逻辑正转，默认驱动 IN1 为高。实际轮向按下方步骤校准。占空比上限为 20%。方向按钮仅在按住时发送续传，松手或点「停车」时发送停车指令。STM32 在 350 ms 内收不到有效点动续传就会把 PWM 清零并拉低 STBY。没有 STM32 遥测时，页面保留引脚表和串口状态并锁定点动。

仅连接 ESP32-C3 也可以先查看页面。要启用 PWM 遥测和点动，需要把当前版本的 ESP32-C3 与 STM32 固件分别烧录到对应开发板。

四轮俯视图和滚动曲线使用 STM32 回传的带方向占空比。曲线支持 10 / 30 / 60 秒窗口和逐路开关，失联时断开曲线。滚子动效随占空比和方向变化，实际轮速由轮端编码器测量。

串口监视器支持 RX、TX 和系统记录筛选、ASCII / HEX 显示、暂停、清屏及文本导出。时间戳从 ESP 启动起计，RX/TX 每条记录对应 UART 驱动的一段实际字节。设备 RAM 保留最近 80 条记录，浏览器保留最近 600 条。暂停期间继续接收，清屏清除当前网页的记录。诊断输入支持 `PING,0` 至 `PING,9999`。日志里的 TX 和 RX 显示实际串口序号，系统记录显示对应的网页请求号或超时。

### 页面如何运行

HTML、CSS 和 JavaScript 的源码在 `ESP32_C3/main/web/`。构建时 ESP-IDF 的 `EMBED_TXTFILES` 把三个文件链接到应用固件的只读数据，随固件烧录进 SuperMini 的 Flash。ESP32-C3 自带 HTTP 服务，通过 Wi-Fi 热点向浏览器发送页面和 API 数据。动画和曲线在浏览器中绘制。STM32 通过 UART 上报 PWM，浏览器通过 HTTP 发出点动请求，ESP 再通过 UART 送到 STM32。使用时只需连接车载热点，无需在上位机运行网页服务器。

## STM32 联调协议

| SuperMini | STM32F407VET6 |
|---|---|
| TX / GPIO21 | PA3 / USART2_RX |
| RX / GPIO20 | PA2 / USART2_TX |
| GND | GND |

两端使用 **3.3 V 逻辑、115200、8N1、无硬件流控**。SuperMini 的 USB Serial/JTAG 用于固件日志。STM32 的串口解析应忽略复位时可能出现的 ROM 启动字节，并只识别完整有效报文。

1. 无线端发送 `PING,42` 加 LF。无线请求号为 0–9999。
2. ESP 向 STM32 发送 `PING,<序号>` 加 LF。ESP 为每次串口请求分配独立的无符号 32 位十进制序号。
3. STM32 收到后返回 `PONG,<原序号>,STM` 加 LF。ESP 校验序号，再向原无线连接返回 `PONG,42,STM`。
4. 等待超过 500 ms 会返回 `ERR,42,TIMEOUT`。已有一笔串口请求在等待时，后续转发请求返回 `ERR,<无线请求号>,BUSY`。本版本 STM32 应用层已接入应答。

STM32 每 200 ms 发送 `S,<STBY>,<LF>,<RF>,<LB>,<RB>,<舵机1µs>,<舵机2µs>,<舵机3µs>`。ESP 网页点动通过 `J,<方向>,<占空比>` 发送，方向为 `F/B/L/R/Q/E`（前进、后退、左移、右移、左旋、右旋）或 `1/2/3/4`（按 LF、RF、LB、RB 顺序）。停车使用 `J,S,0`。以上串口报文均以 LF 结尾。

每条 `S` 后附一条 `E,CPS,<LF>,<RF>,<LB>,<RB>`，四个数值为最近一次采样的有符号计数每秒。四轮都填入轮端每圈计数后，`E,RPM10,…` 中每个数值除以 10 即为 rpm。`NA` 表示该轮编码器启动失败或当前采样无效。可在网页的 UART 监视器查看原始报文。

用 3.3 V USB-TTL 模拟 STM32 时，将适配器 TX/RX 与 SuperMini RX/TX 交叉连接并共地。在终端读到 ESP 发出的 `PING,<序号>` 后，原样回填该序号即可验证桥接。

## HC-05 手机遥控

使用带稳压底板的 HC-05 模块。接线前断开电源，按模块本体和 H11 的信号名核对方向。

| 主板 H11 | HC-05 |
| --- | --- |
| 2，`PC10 / UART4_TX` | `RXD` |
| 3，`PC11 / UART4_RX` | `TXD` |
| 4，`GND` | `GND` |
| 5，`5 V` | `VCC` |

H11-1 是 STATE，正常遥控时 H11-6 的 EN/KEY 也不需要控制，H12 保持断开。VCC 为 5 V，UART 信号为 3.3 V 逻辑。模块在普通透传模式下使用从机角色和 `9600 8N1`。能以出厂配置配对和收到数据时，可以直接保留模块参数。需要修改时，按随模块提供的指令集确认 AT 模式、从机及串口参数，退出 AT 模式后再配对。

1. 在 Android 系统蓝牙设置配对 HC-05，首次 PIN 可试 `1234`，具体以模块设置为准。用 [Serial Bluetooth Terminal](https://play.google.com/store/apps/details?id=de.kai_morich.serial_bluetooth_terminal) 选 Classic Bluetooth 再连接。先发送 `TEST`，OLED 应显示 `HC-05 RX` 和 `TEST`。普通 HC-05 的 Classic SPP 透传适用于 Android，iPhone 可使用 ESP32-C3 的 BLE 或 Wi-Fi 通道。
2. 架空四轮，用串口终端发 `J,F,10;` 可测试一次前进点动。快捷遥控可在 [Bluetooth Electronics](https://www.keuwl.com/apps/bluetoothelectronics/userguide/ct.html) 的方向键或按键中设置前进 `J,F,10;`、后退 `J,B,10;`、左移 `J,L,10;`、右移 `J,R,10;`、左旋 `J,Q,10;`、右旋 `J,E,10;`。按住每 100 ms 续发，松手以及停车按钮发送 `J,S,0;`。
3. HC-05 接收分号、LF 或 CRLF 结尾的同一套点动帧，占空比范围为 1–20%。350 ms 未收到当前控制端的有效移动帧后停车。运动期间由先取得控制的一路续发，任一路都可发送停车。用 HC-05 时可以单独运行 STM32 和 HC-05。

## OLED 调试界面

主板 H10 提供 `PB9/SDA`、`PB8/SCL`、`3.3 V` 和 `GND`。固件按 **128×64、I²C、SSD1306** 模块实现，先试 7 位地址 `0x3C`，再试 `0x3D`。H10 引脚 1 至 4 依次是 SDA、SCL、3.3 V、GND，接线时按信号名称对应模块引脚。

STM32 上电或松开 NRST 复位键后，OLED 播放 **Kumori** 动画。画面淡出后进入调试界面，无数据时显示 `Waiting...`，三个点逐个亮起并循环。接收的数据和点动指令按以下规则显示。

- HC-05 的普通数据在 `HC-05 RX` 下显示。分号或换行结束一组数据，连续 40 ms 未收到字节时也会显示这一组。点动指令需要在同一组内带上分号或换行。
- ESP32-C3 的 BLE 调试助手向 Nordic UART 写入特征 `6E400002-…` 写入普通数据，OLED 在 `BLE RX` 下显示该次写入。此功能需要 STM32 和 ESP32-C3 均烧录本版固件。`PING,42` 等原有诊断命令仍以 LF 结尾。
- 每次预览前 28 字节，超出显示范围时标题出现 `+`。可打印 ASCII 直接显示，二进制与非 ASCII 数据以十六进制显示。最近的数据保留约 4 秒。
- 被 STM32 接受的点动命令优先显示前后箭头、左右横移箭头、旋转、单轮或停车图标。动作结束后回到仍有效的数据预览或等待动画。

STM32 使用 PH0/PH1 的外部 8 MHz 晶振（HSE）驱动 PLL，系统时钟为 168 MHz。若晶振起振超时，固件停在 `Error_Handler`，OLED 还未初始化。上板确认时可用 ST-Link 查看 `RCC_CR.HSERDY = 1`、`RCC_PLLCFGR.PLLSRC = 1` 和 `RCC_CFGR.SWS = 0b10`，这表示系统正在使用由 HSE 驱动的 PLL。

需要在等待界面恢复 ESP32-C3 的连接标志时，把 `App/connection_screen.hpp` 中的 `CHASSIS_OLED_SHOW_ESP32` 改为 `1` 并重新构建 STM32 固件。这个开关只影响等待页的 C3、BLE、Wi-Fi 状态标志，BLE 数据仍会出现在调试界面。

屏幕使用 12 像素文泉驿点阵宋体，覆盖可打印 ASCII 和屏幕方向标签，共 118 个字形，数组占 1795 字节。字模随 STM32 固件编译。[字模来源与许可](App/Fonts/FONT-LICENSE.md)

## STM32 底盘算法与上板校准

车体坐标以前进、左移和俯视逆时针为正。混控按 LF、RF、LB、RB 顺序输出四轮目标，超过任一轮上限时按同比例缩放。算法在 `App/chassis_control.cpp`，外设接入和每轮标定值在 `App/chassis_app.cpp`。

| 轮位 | 点动编号 | PWM | 编码器 |
| --- | --- | --- | --- |
| LF 左前 | 1 | TIM1 CH1 | TIM2（32 位） |
| RF 右前 | 2 | TIM1 CH2 | TIM3（16 位） |
| LB 左后 | 3 | TIM1 CH3 | TIM4（16 位） |
| RB 右后 | 4 | TIM1 CH4 | TIM5（32 位） |

1. 架空底盘，单轮低占空比点动，确认轮位和物理正转。某轮方向反了就把对应的 `motorSign` 改为 `-1`。
2. 停车后手转同一轮，查看串口 `E,CPS`，确认物理正转时读数为正。读数为负就把对应的 `encoderSign` 改为 `-1`。测速约每 20 ms 更新，按实际经过时间换算。
3. 用调试器读取该轮定时器的 `CNT`，在轮胎上做标记并手转整圈。记录计数差的绝对值，多圈测量时除以圈数，注意计数器回绕。把结果填入该轮的 `countsPerWheelTurn`。TI12 模式已经按正交四倍频计数，直接填入测得的轮端值。
4. 校准后验证前后、横移、旋转、松手停车和断开串口后的停车。记录各轮最低稳定占空比。固件当前使用开环点动，单轮 PI 已有电脑端测试，待实测后整定增益再启用。

在仓库根目录可以运行电脑端回归测试和 STM32 构建。电脑端测试需要本机 C++17 编译器和 Ninja。

```powershell
cmake -S Tests -B build/host -G Ninja -DCMAKE_CXX_COMPILER=g++
cmake --build build/host
ctest --test-dir build/host --output-on-failure
cmake --preset Debug
cmake --build --preset Debug
cmake --preset Release
cmake --build --preset Release
```

## 版本记录

### v0.5.7 · 2026-12-08 · Dot Kumo

- 恢复 STM32 由外部 8 MHz 晶振启动，撤销临时的 HSI 回退。系统时钟继续使用 168 MHz。

### v0.5.6 · 2026-12-06 · Dot Kumo

- OLED 增加普通数据预览、循环点亮的 `Waiting...` 和随点动命令变化的方向图标。
- ESP32-C3 将 BLE 写入以独立帧送给 STM32 显示，HC-05 透传数据可直接预览。增加数据与控制指令隔离、等待动画、方向图标和 I²C 补传回归验证。

### v0.5.5 · 2026-12-06 · Dot Kumo

- OLED 默认只显示 HC-05 的数据活动，STM32 从 HC-05 收到首个串口字节后触发 Kumori 加载动画淡出。
- 将 ESP32-C3 的屏幕显示与启动触发放在同一个编译开关下，可恢复双模块界面。

### v0.5.4 · 2026-12-06 · Dot Kumo

- HC-05 的 UART4 接入底盘点动，支持手机方向键、旋转、松手停车及 350 ms 续传超时停车。
- 两路无线按独立的帧边界解析，运动期间由当前控制端续发，两路均可停车。增加控制切换、帧隔离、超时和异常接收回归验证。

### v0.5.3 · 2026-12-05 · Dot Kumo

- 修复外部高速时钟起振超时导致的启动黑屏。启动时回退到片内高速时钟，维持底盘外设原有的标称频率。

### v0.5.2 · 2026-12-05 · Dot Kumo

- Kumori 启动动画以旋转的加载图标等待 HC-05 或 ESP32-C3 与主板通信，检测到任一路后淡出并显示连接指示屏。
- 增加两路分别触发、HC-05 提前发来数据及等待期间持续旋转的模拟验证。

### v0.5.1 · 2026-12-05 · Dot Kumo

- 新增 STM32 上电和复位时播放的 Kumori OLED 动画。
- OLED 按页分段更新变化的像素，播放结束后显示实时连接状态。

### v0.5.0 · 2026-12-04 · Dot Kumo

- 新增 SSD1306 连接指示屏，显示 HC-05 串口活动、ESP32-C3 链路和 BLE、Wi-Fi 连接状态。
- 使用 LEDFont 生成按需压缩字模，通过 I²C 分段刷新屏幕。
- 新增电脑端状态超时、串口隔离和 OLED 刷新验证。

### v0.4.0 · 2026-12-03 · Dot Kumo

- 提取 C++ 麦轮混控，支持平移与旋转叠加、同比例限幅和逐轮点动。
- 启动四路正交编码器，增加跨回绕测速、逐轮方向与每圈计数标定、独立的 `E` 诊断报文。
- 加强停车处理，显式停止、串口接收错误与溢出均清零 PWM 并拉低 STBY。移动帧超时仍为 350 ms，串口发送改为中断方式。
- 增加电脑端算法与模拟外设测试，覆盖单轮 PI、防积分饱和、点动、编码器和停车边界。

### v0.3.1 · 2026-12-01 · Dot Kumo

- 舵机监看同时显示 TIM8 比较值与按 20 ms 周期换算的 PWM 百分比。

### v0.3.0 · 2026-12-01 · Dot Kumo

- 用 Material 3 的表面配色、圆角卡片和分段控件改版调试台，新增四轮俯视图及滚子动效。
- 新增四路实时 PWM 曲线和可切换的 10 / 30 / 60 秒窗口。
- 增加 UART 原始字节记录、时间戳、ASCII / HEX 切换、方向筛选、暂停、清屏、导出和 PING 诊断。
- 将页面的 HTML、CSS 和 JavaScript 分开维护，并确认三者均随 ESP32-C3 固件嵌入 Flash。

### v0.2.0 · 2026-12-01 · Dot Kumo

- 在 SuperMini 固件中嵌入 HTML 调试台，增加引脚表、PWM 与串口遥测和浏览器点动。
- STM32 C++ 应用接入 USART2 请求应答、定时状态上报、四轮开环点动和失联停车。

### v0.1.0 · 2026-12-01 · Dot Kumo

- 首次同步 STM32 CubeMX/C++ 工程，包含按原理图核对的外设配置及 C++ 应用入口。
- 新增 SuperMini 固件，支持 NimBLE BLE UART、带独立密码的 Wi-Fi 热点、TCP 服务与 STM32 串口桥。
- 加入本机与串口往返两种诊断请求，以及帧长度限制、串口超时和迟到应答过滤。
