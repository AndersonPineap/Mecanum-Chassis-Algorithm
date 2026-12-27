package com.example.kumoriremote

import java.security.MessageDigest
import java.security.SecureRandom
import java.util.zip.CRC32
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

const val HELLO=0
const val POLL=1
const val CONFIG=2
const val BEGIN=3
const val UNLOCK=4
const val STOP=5
const val END=6
const val INPUT=7
const val CLEAR=8
const val TRIAL=9
const val BENCH=10
const val JOG=11
const val RELEASE=12
const val HOLD=255

fun ByteArray.u(i:Int)=get(i).toInt() and 255
fun ByteArray.n(i:Int,width:Int=4):Int = (0 until width).fold(0){v,k->v or (u(i+k) shl (8*k))}
fun ByteArray.put(i:Int,v:Int,width:Int=4) { repeat(width){set(i+it,(v ushr (8*it)).toByte())} }
fun ByteArray.hash32()=CRC32().apply { update(this@hash32) }.value.toInt()
fun String.unhex():ByteArray {
    require(matches(Regex("[a-fA-F0-9]{32}")))
    return chunked(2).map { it.toInt(16).toByte() }.toByteArray()
}
class Wire(key:ByteArray) {
    private val mac=Mac.getInstance("HmacSHA256").apply { init(SecretKeySpec(key,"HmacSHA256")) }
    private fun tag(b:ByteArray)=mac.doFinal(b.copyOf(36)).copyOf(8)
    private fun crc(b:ByteArray):Int {
        var c=65535
        repeat(44){i->
            c=c xor (b.u(i) shl 8)
            repeat(8){ c=(c shl 1) xor if(c and 32768!=0) 0x1021 else 0 }
        }
        return c and 65535
    }
    fun pack(type:Int,source:Int,sid:Int,seq:Int,nonce:Int,tick:Int,payload:ByteArray=ByteArray(16)):ByteArray {
        require(payload.size==16)
        val b=ByteArray(46)
        b[0]=0xa2.toByte(); b[1]=type.toByte(); b[2]=source.toByte()
        b.put(4,sid); b.put(8,seq); b.put(12,nonce); b.put(16,tick)
        payload.copyInto(b,20); tag(b).copyInto(b,36); b.put(44,crc(b),2)
        val out=ByteArray(48)
        var start=0
        for(i in b.indices) if(b[i].toInt()==0) {
            out[start]=(i+1-start).toByte(); start=i+1
        } else out[i+1]=b[i]
        out[start]=(47-start).toByte()
        return out
    }
    fun read(frame:ByteArray):ByteArray? {
        if(frame.size!=48 || frame.indexOf(0)!=47) return null
        val b=frame.copyOfRange(1,47)
        var p=frame.u(0)
        while(p<47) { b[p-1]=0; p+=frame.u(p) }
        if(p!=47 || b.u(0)!=162 || b.u(3)!=0 || crc(b)!=b.n(44,2)) return null
        return b.takeIf{MessageDigest.isEqual(tag(it),it.copyOfRange(36,44))}
    }
}

data class Status(val b:ByteArray) {
    val nonce=b.n(12)
    val tick=b.n(16)
    val flags=b.u(20)
    val fault=b.u(21)
    val remaining=b.n(22,2)
    val hash=b.n(24)
    val grip=b.u(28)
    val owner=b.u(29)
    val action=b.n(30,2)
    val index=b.u(32)
    // Combo indices are 0..23. A route uses the top three bits for its phase.
    val routePhase=RoutePhase.entries.getOrNull(index ushr 5)?:RoutePhase.Aborted
    val routeId=if(routePhase==RoutePhase.Idle) 0 else b.u(30)
    val routeMm=b.n(31,2) and 8191
    val result=b.u(33)
    val mode=b.u(34)
    val version=b.u(35)
    val armed=flags and 1!=0
    val still=flags and 2!=0
    val clearable=flags and 4!=0
    val finished=flags and 8!=0
    val spin=flags and 16!=0
    val bench=false
    val synced=flags and 32!=0
    val testing=flags and 64!=0
    val mine=flags and 128!=0
}

data class Step(val lift:Int=0,val spin:Int=0,val grip:Int=HOLD,val ms:Int=400)
data class Combo(val name:String,val steps:List<Step>)
data class Profile(
    val neutralA:Int=1500,val neutralB:Int=1500,val maxA:Int=40,val maxB:Int=40,
    val reverse:Int=0,val low:Int=30,val high:Int=170,val open:Int=60,val shut:Int=170,
    val caps:List<Int> = listOf(25,100),val turns:List<Int> = listOf(20,55),
    val curve:Int=180,val lqr:Boolean=false,
    val combos:List<Combo> = listOf(Combo("夹取",listOf(Step(grip=115), Step(lift=25,ms=300)))),
    val gripRate:Int=100
) {
    fun validate():Profile {
        require(neutralA in 1300..1700 && neutralB in 1300..1700 && maxA in 1..100 && maxB in 1..100)
        require(reverse in 0..7 && low in 0..179 && high in low+1..180 && open in low..high && shut in low..high && open!=shut)
        for(v in listOf(caps,turns)) require(v.size==2 && v[0] in 1..100 && v[1] in v[0]..100)
        require(curve in 100..300 && gripRate in 1..360 && combos.size<=12)
        for(c in combos) {
            require(c.name.isNotBlank() && c.name.length<=12 && c.steps.size in 1..24)
            for(s in c.steps) require(s.lift in -100..100 && s.spin in -100..100 &&
                (s.grip==HOLD || s.grip in low..high) && s.ms in 100..3000)
        }
        return this
    }
    fun config()=ByteArray(16).also { b->
        b[0]=1; b[1]=(reverse+if(lqr)8 else 0).toByte()
        b.put(2,neutralA,2); b.put(4,neutralB,2)
        listOf(maxA,maxB,low,high,open,shut,caps.last(),turns.last()).forEachIndexed{i,v->b[i+6]=v.toByte()}
    }
}

class Controls {
    var route:AutoRun?=null
    var f=0; var r=0; var yaw=0; var lift=0; var spin=0; var grip=HOLD
    var spinMode=false
    var warn=false
    var combo:Combo?=null
    var id=0; var index=0
    var trial=0; var value=0
    fun play(c:Combo) {
        manual(); combo=c; id=id%65535+1; index=0
    }
    fun manual() { combo=null; lift=0; spin=0; grip=HOLD }
    fun reset() { manual(); route=null; spinMode=false; warn=false; f=0; r=0; yaw=0; trial=0; value=0 }
    fun advance(s:Status) {
        val c=combo?:return
        if(s.action==id && s.index==index && s.finished) {
            if(index+1<c.steps.size) index++ else manual()
        }
    }
    fun drive()=route?.payload(warn) ?: ByteArray(16).also { b->
        val s=combo?.steps?.get(index)
        listOf(f,r,yaw,s?.lift?:lift,s?.spin?:spin,s?.grip?:grip).forEachIndexed{i,v->b[i]=v.toByte()}
        if(s!=null) { b.put(6,id,2); b[8]=index.toByte(); b.put(9,s.ms,2) }
        if(spinMode) b[11]=1
        if(warn) b[11]=(b[11].toInt() or 2).toByte()
    }
}
fun newSession():Int=SecureRandom().nextInt().let{if(it==0) 1 else it}
