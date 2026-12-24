# 麦克纳姆四驱底盘 · DriverBoard 固件

面向新版 STM32F407VET6 DriverBoard。主控使用内部 HSI + PLL，标称 168 MHz。当前代码只保留 **Ultimate 比赛版本**，Monitor、Bench 和 MotorPulse 等台架/诊断构建均已移除；旧待维修主板继续停用。

| 模块 | 工程入口 | 说明 |
|---|---|---|
| STM32 主控固件 | [STM32 使用说明](STM32/README.md) | 只保留 Ultimate 模式；App 按 Security / Telecommunication / Peripheral 组织 |
| 代码导览 | [STM32 README](STM32/README.md) | 内含主循环、控制链路、安全边界和给评委的讲解顺序 |
| 单车标定 | [运动标定](STM32/Scripts/Agent Scripts/运动标定.md) | 轮速 PI、前馈、换向与航向 PD/LQR 参数说明 |
| ESP32-C3 Wi-Fi 桥 | [ESP32 说明](ESP32/README.md) | 热点 `KumoriCar`，UDP 192.168.4.1:4073 |
| Android 遥控 APP | [Android 工程](../Android/README.md) | 源码与已构建的 Debug APK |
| STM32 交付镜像 | [Ultimate.hex](固件/HEX/Ultimate.hex) | 唯一固件交付件，带本车私有标定和密钥 |
| 实车测试交接 | [DriverBoard 测试交接](固件/Source/DriverBoard_测试交接.md) | 台架和地面测试记录、标定历史 |

## 首次使用

1. 烧录前先读[烧录与 WFI 核查](烧录与WFI核查.md)。SWD 使用 H2 五线接口，保持 H17 断开；H18 的两个脚分别为 3.3 V 和地，禁止短接。
2. 烧写、调试和复位前断开电机及舵机负载，确认供电和接线正确。
3. 烧录 `Ultimate.hex` 后按一次物理 NRST，保持车身静止并等待 IMU 完成 100 个静止样本校零；OLED 顶行应显示 `RAC HSI`。
4. APP 连接热点 `KumoriCar`（密码 `Kumori123`），填写本车密钥并关闭 LQR 航向后再进行低速测试。

## 带载前需要确认

- **电机电流**：软件限幅不能替代逐桥硬件限流；需要独立限流、物理断能和温升验证，不要用真实堵转测试保护。
- **供电与回灌**：核对 VM 尖峰、制动回灌和降压电路；PVD 只能检测主控供电。
- **停机距离**：STBY 拉低后车轮会滑行，软件停止、断链和看门狗不能替代物理断电。
- 更完整条件见[硬件保护指南](../Hardware_Design/新版PCB_硬件保护开发指南.md)以及 [STM32 README](STM32/README.md)。
