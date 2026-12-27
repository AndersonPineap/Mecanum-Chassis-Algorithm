package com.example.kumoriremote

// Both routes use the same body-frame commands after manual placement.
data class AutoConfig(
    val wheelbase:Int=190, val wheelDia:Int=80,
    val fwdSpeed:Int=30, val strafeSpeed:Int=30,
    val fwdTrim:Int=100, val strafeTrim:Int=100
) {
    // Front wheel reference points differ by 800 mm, with opposite starting headings.
    val forwardMm get()=800+wheelbase
    fun validate():AutoConfig {
        require(wheelbase in 100..600 && wheelDia in 20..200)
        require(fwdSpeed in 5..100 && strafeSpeed in 5..100)
        require(fwdTrim in 50..200 && strafeTrim in 50..200)
        return this
    }
}

enum class AutoState { Off, WaitCal, Choose, Running, ResetWait, Done }

enum class RoutePhase(val label:String) {
    Idle("等待主控"), Forward("前进"), Coast("前进停稳"), Right("向右横移"),
    Settle("横移停稳"), Done("完成"), Aborted("未到位")
}

data class AutoRun(val id:Int,val config:AutoConfig,val limit:Int) {
    init {
        require(id in 1..255 && limit in 5..100)
        config.validate()
    }

    // INPUT flag 4 is reserved for a route. No joystick, spin or combo fields are mixed in.
    fun payload(warn:Boolean)=ByteArray(16).also { b->
        b[0]=minOf(limit,config.fwdSpeed).toByte()
        b[1]=minOf(limit,config.strafeSpeed).toByte()
        b[5]=HOLD.toByte()
        b[8]=id.toByte()
        b.put(9,config.forwardMm,2)
        b[11]=(if(warn) 6 else 4).toByte()
        b[12]=config.wheelDia.toByte()
        b[13]=config.fwdTrim.toByte()
        b[14]=config.strafeTrim.toByte()
    }
}
