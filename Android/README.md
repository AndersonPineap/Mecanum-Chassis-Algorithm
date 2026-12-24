# Kumori Remote 2.0

新版 PCB3 比赛遥控器。Android 原生 Kotlin 与自绘触控面板，minSdk 31，compileSdk 和 targetSdk 37。无云端或账号依赖。默认包名 com.example.kumoriremote。签名为本机开发调试签名，供车主安装联调。

## 从工程构建

在本目录执行。Android Studio 的 JBR 对应 Gradle 工程所需 JDK 25。首次同步需联网下载 Gradle 依赖。

~~~powershell
$env:JAVA_HOME='D:/Android Studio/jbr'
.\gradlew.bat assembleDebug testDebugUnitTest lintDebug assembleDebugAndroidTest
~~~

安装包在 app/build/outputs/apk/debug/app-debug.apk。Android 17 真机需授予附近设备及本地网络相关权限。首次请求指定热点时按系统提示确认。Wi-Fi 套接字只绑定系统返回的车辆网络。蓝牙只使用已配对的经典 SPP。两个通道共用每车主控认证密钥。首次配置看交付目录的使用说明。

## 代码入口

| 文件 | 职责 |
|---|---|
| MainActivity.kt | 前后台、权限、断线重建、文件选择与导入确认 |
| Deck.kt | 横屏驾驶、多指追踪、摇杆曲线、长按与手动接管 |
| Settings.kt、Storage.kt | 参数与动作编辑、独立试动、JSON 校验、Android Keystore |
| Wire.kt、Pilot.kt | V2 编解码、HMAC、CRC、主控应答、时限与动作 |
| Radio.kt | 指定热点 UDP 与 HC-05 RFCOMM，最新帧发送 |

## 纯模拟回归

PCB3 V2 主控联测使用前台应答驱动的蓝牙调度。收到最新 POLL 回执后发出一次已请求的解锁，收到解锁回执后立即发送零输入，后续按回执推进。停止和退出可取消等待中的解锁。蓝牙周期请求间隔至少 80 ms，上一帧未确认时跳过定时发送。固定往返 130 ms 会使相邻两次往返达到主控 260 ms 运动截止条件。实测时检查相邻两次往返与 UI 调度延迟，不能只看单帧平均值。

先构建本工程 Debug 和相邻底盘工程的主机测试，再从 `Mecanum_Chassis/Algorithm/STM32` 执行 `python "Scripts/Agent Scripts/android/run.py"`。脚本使用 Gradle 编译的 Kotlin 类与 C++ 寄存器模型进行离线互测，不连接硬件。

在另一终端从底盘工程 Algorithm/RemoteTests 目录执行 `python car.py`，它只绑定本机 127.0.0.1:4073。设 `$env:KUMORI_LOOPBACK='1'` 后在本工程运行 `.\gradlew.bat testDebugUnitTest --rerun-tasks` 将额外验证真实 UDP 回环。未设置此变量时该用例跳过。

仅对专用且无车主数据的 Android SDK 虚拟设备运行下一组测试。使用新启动的模拟主控，先关闭首次全屏系统提示。把示例 emulator-5572 换成实际虚拟设备编号。测试只在模拟器的调试 APK 内使用 AVD 路由至 10.0.2.2，不向实车发送测试报文。

~~~powershell
adb -s emulator-5572 install -r -g app/build/outputs/apk/debug/app-debug.apk
adb -s emulator-5572 install -r app/build/outputs/apk/androidTest/debug/app-debug-androidTest.apk
adb -s emulator-5572 shell am instrument -w -e simulation yes com.example.kumoriremote.test/androidx.test.runner.AndroidJUnitRunner
~~~

本轮采用只读 API 37 AVD。若本机 Windows 版模拟器加载依赖失败，可用独立的 SDK 模拟器临时副本确保 qemu 后端能找到 lib64 下的 DLL，使用 guest 图形和禁用 Vulkan 的方式启动。无需更改 Android Studio 的 SDK 安装。
