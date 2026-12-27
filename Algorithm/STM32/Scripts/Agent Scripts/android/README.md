# Kumori Remote 与 STM32 主机模型互测

在 STM32 工程根目录执行 `python "Scripts/Agent Scripts/android/run.py"`。需要 JDK 21、已构建的
`Scripts/Agent Scripts/build/ultimate.exe`、相邻的 Android.KumoriRemote Debug 编译产物和 Gradle 缓存里的
Kotlin 标准库。路径可用 `--model`、`--app`、`--classes`、`--stdlib` 和 `--java` 指定。
脚本只读取 Android 工程，直接调用其 Pilot、Wire、Profile 与 Controls 类。
测试密钥仅用于本机子进程，收发通过标准输入输出，不访问设备。

两端口均覆盖握手、配置、试动、许可、手动控制、组合动作、持续输入 500 帧、
停车、结束和释放。夹爪目标在 TIM8 更新前允许回报上一目标，下一帧必须回报新值。
Wi-Fi 模拟往返 10 ms、发包间隔 32 ms。蓝牙模拟前台收到应答后以同一时间戳调用
`receive` 和 `pulse`。等待期间在第 80 ms 再调用一次 `pulse`，验证不会重复发包。
当用户在等待 POLL 应答时点击解锁，APP 先等新应答，再发送一次 UNLOCK。
此时点击 STOP 必须取消待发送的 UNLOCK。

## 蓝牙往返和丢应答

主控从本地接受指令起算 700 ms 运动租约。POLL 只保留会话。220 ms 帧龄上限不作为租约起点，超龄应答仍被 APP 丢弃。

固定往返 100、110、120、129、130、140、200 ms 均运行完整流程。300 ms 和 400 ms 用例验证拒绝超龄应答。丢应答测试在 100 和 200 ms 下分别运行 20、10 条运动帧并丢弃最后一条应答。APP 先停止本地驾驶。旧 tick 不可用时，以原会话 HELLO 取得新 tick，再检查已撤销运动许可、owner 保留以及无自动重启。另测 200 ms 往返下的超龄 STOP 能等到新应答后重发，以及 STOP 可取消待发送的蓝牙解锁。

这些用例使用模拟时钟及固定往返延迟。时延分布、突发丢包与物理输出时序属于实车验收。
