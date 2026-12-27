package com.example.kumoriremote

import kotlin.math.PI

// 自动段参数：只保存在 APP 本机，不下发给主控。
// A 框：x=2500~2600、y=100~300 mm；B 框：x=3400~3500、y=800~1000 mm（原点为场地左上角）。
data class AutoConfig(
    val wheelbase:Int=190,val track:Int=200,val wheelDia:Int=80,
    val fwdSpeed:Int=30,val turnSpeed:Int=55,val turnTrim:Int=100
) {
    fun validate():AutoConfig {
        require(wheelbase in 100..600 && track in 100..600 && wheelDia in 20..200)
        require(fwdSpeed in 5..100 && turnSpeed in 5..100 && turnTrim in 50..200)
        return this
    }
}

enum class AutoState { Off, WaitCal, Choose, Running, ResetWait, Done }

data class AutoPhase(val forward:Int,val yaw:Int,val ms:Long,val label:String)

object AutoPlan {
    // 主控 vehicle.hpp 的 maxRpm 满量程，用于把速度百分比换算成 RPM。
    private const val MAX_RPM=150.0
    private const val PAUSE_MS=250L
    // A 起点：左前轮投影在 A 框右上角 (2600,100)，车头朝右。
    // B 起点：右前轮投影在 B 框左上角 (3400,800)，车头朝左。
    private const val A_FRONT_WHEEL_X=2600.0
    private const val B_FRONT_WHEEL_X=3400.0
    private const val A_TOP_Y=100.0
    private const val B_TOP_Y=800.0

    // seg: 0 = A→B（右行→右转朝下→下行→右转朝左），1 = B→A（左行→右转朝上→上行→右转朝右）
    fun build(seg:Int,c:AutoConfig,turnLimit:Int):List<AutoPhase> {
        val fwd=c.fwdSpeed.coerceIn(5,100)
        val turn=c.turnSpeed.coerceIn(5,turnLimit.coerceAtLeast(5))
        val rpmF=fwd*MAX_RPM/100.0
        val v=rpmF*PI*c.wheelDia/60.0
        // 车体中心：A 为 (2600-L/2, 100+W/2)，B 为 (3400+L/2, 800+W/2)，
        // 两段中心位移分别是 800+L 与 700（与轮距无关，轮距只影响旋转角速度换算）。
        val d1=(B_FRONT_WHEEL_X-A_FRONT_WHEEL_X)+c.wheelbase
        val d2=B_TOP_Y-A_TOP_Y
        val t1=(d1/v*1000.0).toLong().coerceAtLeast(100L)
        val t2=(d2/v*1000.0).toLong().coerceAtLeast(100L)
        val rpmT=turn*MAX_RPM/100.0
        val vw=rpmT*PI*c.wheelDia/60.0
        val omega=vw/((c.wheelbase+c.track)/2.0)
        val tt=((PI/2)/omega*1000.0*c.turnTrim/100.0).toLong().coerceAtLeast(150L)
        val first=if(seg==0) "右行" else "左行"
        val second=if(seg==0) "下行" else "上行"
        val turn1=if(seg==0) "右转朝下" else "右转朝上"
        val turn2=if(seg==0) "右转朝左" else "右转朝右"
        return listOf(
            AutoPhase(fwd,0,t1,first),
            AutoPhase(0,0,PAUSE_MS,"停顿"),
            AutoPhase(0,turn,tt,turn1),
            AutoPhase(0,0,PAUSE_MS,"停顿"),
            AutoPhase(fwd,0,t2,second),
            AutoPhase(0,0,PAUSE_MS,"停顿"),
            AutoPhase(0,turn,tt,turn2),
            AutoPhase(0,0,PAUSE_MS,"停顿")
        )
    }
}
