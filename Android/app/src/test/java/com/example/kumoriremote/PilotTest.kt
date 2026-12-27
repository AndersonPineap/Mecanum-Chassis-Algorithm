package com.example.kumoriremote

import org.junit.Assert.*
import org.junit.Test
import java.net.*

class PilotTest {
    val key=ByteArray(16){it.toByte()}
    val w=Wire(key)
    fun ByteArray.hex()=joinToString(""){"%02x".format(it)}
    @Test fun vectors() {
        val b=w.pack(0,1,0x12345678,1,0,0)
        assertEquals("02a2020106785634120101010101010101010101010101010101010101010101010101010b21afdcf21208f4f886bb00",b.hex())
        val cfg=Profile().config()
        assertEquals(0xca9617ac.toInt(),cfg.hash32())
        assertEquals("04a20201067856341203010107ddccbbaae8030102010ddc05dc0528281eaa3caa6437010bc04e6271c0c17d2cee4400",
            w.pack(2,1,0x12345678,3,0xaabbccdd.toInt(),1000,cfg).hex())
        val c=Controls().apply { f=10; r=-20; play(Combo("a",listOf(Step(30,0,112,300)))) }
        assertEquals("04a20702067856341209010107ddccbbaae20401030aec021e03700101032c01010101010bd1266a76c4dc27e5297100",
            w.pack(7,2,0x12345678,9,0xaabbccdd.toInt(),1250,c.drive()).hex())
        for(i in b.indices) assertNull(w.read(b.clone().apply { this[i]=(u(i) xor 1).toByte() }))
        assertNull(Wire(ByteArray(16)).read(b))
    }
    @Test fun routePackets() {
        val run=AutoRun(211,AutoConfig(strafeSpeed=40,strafeTrim=115),35)
        val ctl=Controls().apply { spinMode=true; yaw=50; route=run; warn=true }
        assertEquals("1e23000000ff0000d3de030650647300",ctl.drive().hex())
        ctl.reset()
        assertNull(ctl.route)
        assertEquals("0000000000ff00000000000000000000",ctl.drive().hex())
        val ack=ByteArray(46)
        ack[30]=211.toByte()
        ack.put(31,(3 shl 13) or 612,2)
        val status=Status(ack)
        assertEquals(RoutePhase.Right,status.routePhase)
        assertEquals(612,status.routeMm)
        assertEquals(211,status.routeId)
        ack[32]=23
        assertEquals(RoutePhase.Idle,Status(ack).routePhase)
    }
    @Test fun cancel() {
        val c=Controls().apply{f=31; play(Profile().combos.first()); manual()}
        assertEquals(31,c.f); assertNull(c.combo); assertEquals(HOLD,c.grip)
        assertEquals(0,c.drive().n(6,2))
    }
    @Test fun limits() {
        for(p in listOf(Profile(low=120),Profile(neutralA=1200),Profile(curve=90),
            Profile(caps=listOf(20,50,10)),Profile(combos=listOf(Combo("test",listOf(Step(ms=5000)))))))
            assertTrue(runCatching{p.validate()}.isFailure)
    }
    @Test fun spinModeFlag() {
        val c=Controls().apply{f=25; spinMode=true}
        assertEquals(1,c.drive().u(11))
        c.reset()
        assertFalse(c.spinMode)
        assertEquals(0,c.drive().u(11))
        val status=ByteArray(46).apply{this[20]=16}
        assertTrue(Status(status).spin)
    }
    @Test fun staleAndFakeAck() {
        var pkt=ByteArray(0)
        val p=Pilot(1,key,Profile()){pkt=it}
        p.pulse(100)
        val seq=w.read(pkt)!!.n(8)
        p.receive(w.pack(128,2,p.sid,seq,8,10),101)
        assertNull(p.status)
        p.receive(w.pack(128,1,p.sid,seq,8,10),102)
        assertEquals(10,p.status!!.tick)
        p.receive(w.pack(128,1,p.sid,seq,8,40),130)
        assertEquals(10,p.status!!.tick)
        p.pulse(342)
        assertFalse(p.failed); assertFalse(p.driving)
        assertEquals(STOP,w.read(pkt)!!.u(1))
        p.pulse(562)
        assertEquals(HELLO,w.read(pkt)!!.u(1))
        assertEquals(0,w.read(pkt)!!.n(16))
        p.pulse(1202)
        assertTrue(p.failed)
    }
    @Test fun bluetoothUsesFreshAcks() {
        val sent=mutableListOf<ByteArray>()
        val p=Pilot(2,key,Profile()){ sent+=w.read(it)!! }
        p.auto=false
        var t=1000L
        fun ack(armed:Boolean=false) {
            val q=sent.last()
            val b=ByteArray(16)
            b[0]=(128+32+2+if(armed)1 else 0).toByte()
            b.put(2,600,2); b.put(4,p.profile.config().hash32())
            b[8]=HOLD.toByte(); b[9]=2; b[14]=1; b[15]=1
            t+=110
            p.receive(w.pack(128,2,p.sid,q.n(8),42,t.toInt()-55,b),t)
        }
        p.pulse(t); ack()
        p.pulse(t); assertEquals(POLL,sent.last().u(1))
        p.command(UNLOCK,t+27)
        assertEquals(UNLOCK,p.pending); assertEquals(2,sent.size)
        ack(); p.pulse(t)
        assertEquals(UNLOCK,sent.last().u(1))
        assertEquals(t.toInt()-55,sent.last().n(16))
        repeat(5) {
            ack(true); p.pulse(t)
            assertEquals(INPUT,sent.last().u(1))
            assertEquals(t.toInt()-55,sent.last().n(16))
            val count=sent.size
            p.pulse(t+80)
            assertEquals(count,sent.size)
        }
        p.stop(t+1)
        assertEquals(STOP,sent.last().u(1)); assertFalse(p.driving)
        t+=1; ack(); p.pulse(t)
        p.command(UNLOCK,t+5); p.stop(t+10)
        t+=10; ack(); p.pulse(t)
        assertEquals(POLL,sent.last().u(1))
        assertEquals(1,sent.count { it.u(1)==UNLOCK })
        p.pulse(t+240)
        assertEquals(STOP,sent.last().u(1))
        assertFalse(p.failed); assertFalse(p.driving)
    }
    @Test fun roundTripWithPython() {
        org.junit.Assume.assumeTrue(System.getenv("KUMORI_LOOPBACK")=="1")
        DatagramSocket().use { s->
            s.connect(InetAddress.getByName("127.0.0.1"),4073); s.soTimeout=500
            var p=Pilot(1,key,Profile()){s.send(DatagramPacket(it,it.size))}
            fun clock()=System.nanoTime()/1000000
            fun op(type:Int=-1) {
                if(type<0)p.pulse(clock()) else p.command(type,clock())
                val packet=DatagramPacket(ByteArray(48),48)
                s.receive(packet); p.receive(packet.data,clock())
                assertFalse(p.failed)
            }
            repeat(3){op()}
            assertTrue(p.ready)
            op(BEGIN); assertEquals(600,p.status!!.remaining)
            op(UNLOCK); assertTrue(p.driving)
            p.input.f=12; p.input.play(Profile().combos.first())
            op(); assertEquals(115,p.status!!.grip)
            p.input.manual(); op(); assertEquals(0,p.status!!.action)
            op(STOP); assertFalse(p.driving)
            op(RELEASE)
            p=Pilot(1,key,Profile()){s.send(DatagramPacket(it,it.size))}
            op(); op()
            assertTrue(p.ready); assertFalse(p.driving); assertTrue(p.status!!.remaining>0)
            op(END); assertEquals(0,p.status!!.remaining)
            op(RELEASE)
        }
    }
}
