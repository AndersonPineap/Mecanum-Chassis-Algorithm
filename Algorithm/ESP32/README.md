# PCB3 Radio V2 · ESP32-C3 Pro Mini

本目录只保留比赛用 Wi-Fi 桥。已删除旧 HTTP、网页、BLE 入口。现有主控旧固件不能直接使用。Android 和 STM32 之间的认证数据由桥按原字节转发，桥不持有主控密钥，不负责生成授权、续命令或决定停车。主控必须独立执行超时保护。

## 构建和检查

本机 PowerShell 在本目录执行。ESP-IDF 6.1，目标 esp32c3，4 MB DIO 80 MHz，实际模块待核对。入口为 main/main.cpp，帧检查与会话路由在 main/race.hpp。板上 USB Serial/JTAG 用于日志。

~~~powershell
. 'C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1'
$env:PYTHONUTF8='1'
idf.py -B build-race -D PCB3_CHANNEL=6 build
$gcc=(Get-Command g++).Source
& $gcc "-B$(Split-Path $gcc)/" -std=c++17 -Wall -Wextra Tests/race.cpp -o "$env:TEMP/race.exe"
if ($LASTEXITCODE -eq 0) { & "$env:TEMP/race.exe" }
~~~

可在构建时选 1、6、11 任一信道。切换需重构建和重烧，不在比赛期间改动。tools/audit.py 检查 BT、休眠配置、USB、UART 以及应用与二级引导的 WFI。只使用构建成功且审计通过的 build-race 产物。旧 build 目录不用于本版本。

## 首次部署

1. 先核查实际模块、Flash 大小、供电、地线、UART 交叉、下载接口和启动脚。断开动力与舵机，排除反供，保持车体受支撑。不要改熔丝。只对目标 C3 操作。
2. 对照随包 flash_args 和 flasher_args.json。bootloader/bootloader.bin 放 0x0，partition_table/partition-table.bin 放 0x8000，pcb3_radio.bin 放 0x10000。不要把应用单独写到 0。确认端口后才可从工程目录执行 `idf.py -B build-race -p COM实际端口号 flash monitor`，或从解压后的镜像目录使用 ESP-IDF 环境执行 `python -m esptool --chip esp32c3 -p COM实际端口号 write-flash "@flash_args"`。本次只构建，未烧录。
3. 热点名称和密码已改为编译期固定值：SSID `KumoriCar`，WPA2 密码 `Kumori123`（8–63 字符才符合 WPA2；旧版随机 NVS 密码不再使用）。USB 控制台只打印 `AP KumoriCar UDP 192.168.4.1:4073`。修改热点参数需重建固件并重烧。

## 协议

WPA2 单终端热点，192.168.4.1，UDP 4073。单包一帧，COBS 后含分隔符共 48 字节。UART1 TX GPIO21、RX GPIO20，115200 8N1。主控 USART2 使用 PA3 接收、PA2 发送。HC-05 独立走 STM32 UART4。桥仅接受来源 1 的 V2 包并校验长度、CRC、会话与地址，路由空闲 400 ms 失效。UART 错误或手机断开时丢弃原路由，不发送可能影响其他链路的全局停车帧。路由校验不能替代主控认证。详见 [STM32 对接规范](../STM32F407_遥控系统固件对接.md)。
