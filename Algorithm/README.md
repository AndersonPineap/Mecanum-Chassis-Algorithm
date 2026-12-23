# 麦克纳姆四驱底盘 · DriverBoard 固件

适用于[新版 DriverBoard](../Hardware_Design/新版PCB.epro2) 和[对应原理图](../Hardware_Design/原理图.pdf)。两个子目录可单独作为工程打开。STM32 正式采用内部 HSI 与 PLL，标称 168 MHz，启动不依赖 X1。车主已在新板上确认 HSI Monitor 可以启动、OLED 显示正常、串口可收到消息。Bench 和 Race 沿用这套时钟，实车运动验证待完成。旧实物板仍停用。

| 使用目的 | 工程入口 | 本机已有产物 |
|---|---|---|
| 首次检查接线、串口、计数和显示 | [STM32 使用说明](STM32/README.md) | [Monitor 监测版](STM32/build/Monitor/DriverBoard.hex) |
| C/C++ 源码调试 | [main.c](STM32/Core/Src/main.c) → [C 接口](STM32/App/DriverBoard.h) → [C++ 控制器](STM32/App/control.cpp) | [Debug 符号文件](STM32/build/Debug/DriverBoard.elf) |
| 独立限流、断能条件下的点动测试 | [输出与监督](STM32/App/watch.cpp) | [Bench 台架版](STM32/build/Bench/DriverBoard.hex) |
| 麦克纳姆闭环、舵机与比赛许可 | [单车标定](STM32/tools/运动标定.md) | [Race 无密钥版](STM32/build/Race/DriverBoard.hex) |
| V2 Wi-Fi 比赛桥，需配套新版主控 | [ESP32-C3 使用说明](ESP32/README.md) | [ESP-IDF 镜像清单](ESP32/build-race/flasher_args.json) |

**DriverBoard 固件**　[Current 单轮速度闭环台架版](固件/HEX/Current.hex) · [Ultimate 比赛构建](固件/HEX/Ultimate.hex) · [构建与输出许可说明](STM32/README.md#比赛与台架交付)

**历史联调包**　[新版运控联调包](固件/Source/PCB3-V2-运控联调/使用说明.md) 包含修正蓝牙调度的 APK 及三种无密钥镜像。STM32 已接入 [V2 协议](STM32F407_遥控系统固件对接.md)，缺密钥只做本地诊断。单车 Monitor 可检查 APP 握手及同步。Bench 和 Race 默认禁止执行器输出，实物和标定尚未放行。早先的 PCB3-v2 包仅保留原交付记录，C3 固件未改。

## 首次使用

1. 先读[烧录与 WFI 核查](烧录与WFI核查.md)。用 H2 的五线 SWD 接口，保持 H17 断开。**H18 的两个脚分别为 3.3 V 和地，禁止短接。** 检查其他供电口有无反供。烧写、调试和复位前断开电机及舵机负载。
2. 首次验证选 Monitor。Debug 和 Release 同为监测版。CH340C 使用 115200、8N1 接收 `V2` 和 `Y` 诊断行。SW2 在上电及运行时只翻 OLED 页面。看门狗异常复位后独立停在早期关桥循环。
3. 核对四个电机座的 2 脚电压、5 脚地线与线束。已按霍尔版 13 PPR 配置。减速比暂按资料中的 32 倍，手转输出轴一圈时，串口反馈的计数差应接近 ±1664。每次只转一轮，确认轮位和计数正负号。若每圈差值不对，先修正标定。
4. 检查两颗驱动的 19 脚均为低，再评估台架版。V2 不提供旧网页点动。

## 带载前需要确认

- **电机电流**。项目所附 MG370 资料给出的 12 V 堵转电流为 6.2 A。[TB6612FNG 数据手册第 3 页](https://toshiba.semicon-storage.com/info/TB6612FNG_datasheet_en_20141001.pdf?did=10660&prodName=TB6612FNG#page=3) 的 3.2 A 只适用于 10 ms 单脉冲。本板没有逐轮电流反馈，软件限幅无法限制瞬时电流。需要独立限流、可直接断开能量的措施及温升验证。不要用真实堵转试保护。
- **供电和回灌**。核对 VM 尖峰、制动回灌和两路降压的实测结果。PVD 只能观察主控供电。仅切断电机电源再恢复时，主控可能仍有有效命令。恢复电源前先撤销授权，确认两桥待机。
- **停机距离**。STBY 拉低后车轮会滑行。软件停止键、无线断链和看门狗不能替代物理断能。电机安装方向、四轮正反转、实际停车余量和触发至撤桥的波形仍待实测。

更完整的台架条件见[硬件保护指南](../Hardware_Design/新版PCB_硬件保护开发指南.md)第 1、6、7 节。本版验证项目和镜像指纹见 [STM32 V2 离线验证记录](STM32/验证记录.md)。[原阶段记录](验证记录.md)用于追溯旧镜像。

