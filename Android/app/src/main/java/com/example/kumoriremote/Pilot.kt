package com.example.kumoriremote

// Owned by the foreground UI loop. A blocked UI cannot refresh a drive lease.
class Pilot(val source:Int,key:ByteArray,val profile:Profile,val send:(ByteArray)->Unit) {
    private val wire=Wire(key)
    val sid=newSession()
    private var sequence=0
    private var accepted=0
    private val times=LongArray(32)
    private val types=IntArray(32)
    private val config=profile.config()
    private val hash=config.hash32()
    var status:Status?=null
        private set
    private var heard=-1L
    private var recovering=false
    private val replyAgeMs=220L
    private val pauseAfterMs=240L
    private val reconnectAfterMs=1100L
    var rtt=0
        private set
    val input=Controls()
    var pending=-1
        private set
    private var waiting=0
    private var sentAt=0L
    private var lastTx=-80L
    private val bluetooth get()=source==2
    private var configAttempted=false
    var driving=false
        private set
    var auto=true
    private var lastAuto=0L
    var error=""
        private set
    var failed=false
        private set
    val matched get()=status?.let { it.synced && it.version==1 && it.hash==hash }==true
    val ready get()=!recovering && status?.let { it.mine && it.still && !it.armed && !it.testing && it.fault==0 && matched && pending<0 }==true
    private fun tx(op:Int,now:Long,payload:ByteArray=ByteArray(16)) {
        val s=status
        sequence++
        lastTx=now
        times[sequence%32]=now
        types[sequence%32]=op
        val nonce=if(op==HELLO) 0 else s?.nonce?:0
        val tick=if(op==HELLO) 0 else s?.tick?:0
        send(wire.pack(op,source,sid,sequence,nonce,tick,payload))
    }
    fun command(op:Int,now:Long) {
        if(failed) return
        val s=status
        if(op==STOP || op==RELEASE) {
            driving=false
            input.reset()
            pending=-1
            if(op==STOP && s!=null && now-heard+rtt>=replyAgeMs) recovering=true
        } else {
            if(recovering || s==null || pending>=0 || !s.mine || s.armed || s.testing || !s.still) return
            if(op==CLEAR && !s.clearable || op!=CLEAR && s.fault!=0) return
            if(op==UNLOCK && (!ready || s.remaining==0 || s.mode!=1)) return
            if(op==BEGIN && (!ready || s.remaining>0 || s.mode!=1)) return
            if(op==BENCH && (!ready || s.mode!=2)) return
        }
        if(s==null) return
        error=""
        // The BT round trip consumes most of a lease. Wait for a fresh POLL ACK
        // before sending this single explicit UNLOCK. STOP/RELEASE cancel this wait.
        if(bluetooth && op==UNLOCK && (sequence!=accepted || now!=heard)) {
            if(sequence==accepted) tx(POLL,now)
            waiting=0; sentAt=now; pending=UNLOCK
            return
        }
        tx(op,now,if(op==CONFIG)config else ByteArray(16))
        waiting=sequence; sentAt=now; pending=op
    }
    fun stop(now:Long) = command(STOP,now)
    fun expire() { failed=true; driving=false; input.reset(); pending=-1 }
    fun pulse(now:Long) {
        if(failed) return
        val s=status
        if(s==null) {
            if(!bluetooth || sequence==0 || now-lastTx>=220) tx(HELLO,now)
            return
        }
        if(now-heard>=reconnectAfterMs) { expire(); return }
        if(now-heard>=pauseAfterMs || (pending>=0 && now-sentAt>=260)) {
            if(!recovering) {
                recovering=true
                command(STOP,now)
                return
            }
            pending=-1
        }
        if(recovering) {
            // A lost reply can leave no issued tick that is still fresh.
            if(now-lastTx>=replyAgeMs) tx(HELLO,now)
            return
        }
        if(bluetooth) {
            // Only one periodic frame in flight. Never renew from the same stale ACK.
            if(sequence!=accepted) return
            if(pending==UNLOCK && waiting==0) {
                pending=-1
                if(s.result==0 && now==heard) command(UNLOCK,now)
                return
            }
            if(now-lastTx<80) return
        }
        if(pending>=0) return
        if(!matched && s.mine && !s.armed && !s.testing && s.still && s.fault==0 && !configAttempted) {
            configAttempted=true
            command(CONFIG,now); return
        }
        if(auto && !driving && pending<0 && s.mode==1 && s.mine && s.still && s.fault==0 && matched && !s.testing && now-lastAuto>=180) {
            if(s.remaining==0) { lastAuto=now; command(BEGIN,now); return }
            if(!s.armed) { lastAuto=now; command(UNLOCK,now); return }
        }
        when {
            driving && s.armed && matched -> tx(INPUT,now,input.drive())
            input.trial!=0 && matched && s.mine && !s.armed && s.fault==0 -> {
                val p=ByteArray(16)
                p[0]=input.trial.toByte(); p[1]=input.value.toByte()
                tx(if(input.trial==4)JOG else TRIAL,now,p)
            }
            else -> tx(POLL,now)
        }
    }
    fun receive(frame:ByteArray,now:Long) {
        if(failed) return
        val b=wire.read(frame)?:return
        val seq=b.n(8)
        if(b.u(1)!=128 || b.u(2)!=source || b.n(4)!=sid || seq<=accepted || seq>sequence || sequence-seq>=32) return
        val sent=times[seq%32]
        if(now-sent !in 0 until replyAgeMs) return
        val s=Status(b)
        if(s.nonce==0 || (status!=null && status?.nonce!=s.nonce)) { expire(); return }
        accepted=seq; heard=now; rtt=(now-sent).toInt(); status=s
        val ack=seq==waiting && pending>=0
        if(ack) {
            if(pending==UNLOCK && s.result==0 && s.armed && s.mine && matched && s.remaining>0 && s.fault==0) driving=true
            pending=-1
        }
        if(recovering) {
            driving=false
            input.reset()
            pending=-1
            if((s.armed || s.testing) && s.mine) {
                command(STOP,now)
                return
            }
            recovering=false
        }
        if(s.result!=0) {
            error=listOf("","占用中","已过期","状态不允许","配置错误","输入越界","故障","模式不符","步骤无效").getOrNull(s.result)?:"拒绝 ${s.result}"
            if(types[seq%32]==INPUT && s.armed && s.mine && s.fault==0 && s.result in listOf(5,8)) {
                input.reset()
                return
            }
            if(types[seq%32] in listOf(INPUT,TRIAL,JOG)) {
                recovering=true
                command(STOP,now)
                return
            }
        } else if(error=="占用中") error=""
        if(!s.mine || s.fault!=0 || !matched || !s.armed || s.remaining==0) {
            if(driving) input.reset()
            driving=false
        }
        if(s.armed && s.mine && !driving && pending<0) { expire(); return }
        if(driving && types[seq%32]==INPUT) input.advance(s)
    }
}
