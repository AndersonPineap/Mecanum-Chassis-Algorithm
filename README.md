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
4. 等待超过 500 ms 会返回 `ERR,42,TIMEOUT`。已有一笔串口请求在等待时，后续转发请求返回 `ERR,<无线请求号>,BUSY`。当前 STM32 工程已有 USART2 初始化，串口应答仍需在联调时接入。

用 3.3 V USB-TTL 模拟 STM32 时，将适配器 TX/RX 与 SuperMini RX/TX 交叉连接并共地。在终端读到 ESP 发出的 `PING,<序号>` 后，原样回填该序号即可验证桥接。

## 版本记录

### v0.1.0 · 2026-12-01 · Dot Kumo

- 首次同步 STM32 CubeMX/C++ 工程，包含按原理图核对的外设配置及 C++ 应用入口。
- 新增 SuperMini 固件，支持 NimBLE BLE UART、带独立密码的 Wi-Fi 热点、TCP 服务与 STM32 串口桥。
- 加入本机与串口往返两种诊断请求，以及帧长度限制、串口超时和迟到应答过滤。
