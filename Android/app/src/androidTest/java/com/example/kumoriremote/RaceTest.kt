package com.example.kumoriremote

import android.content.Intent
import android.os.*
import android.view.MotionEvent
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.*
import org.junit.Test

class RaceTest {
    private val inst=InstrumentationRegistry.getInstrumentation()
    @Test fun profiles() {
        val p=Profile()
        assertEquals(p,parseProfile(p.json().toString()))
        assertTrue(runCatching{parseProfile(p.json().put("open",200).toString())}.isFailure)
        assertTrue(runCatching{parseProfile("{bad")}.isFailure)
        assertTrue(runCatching{parseProfile(p.json().put("format",2).toString())}.isFailure)
    }
    @Test fun avd() {
        org.junit.Assume.assumeTrue(InstrumentationRegistry.getArguments().getString("simulation")=="yes" &&
            Build.MODEL.contains("sdk_gphone"))
        val ctx=inst.targetContext
        val store=Storage(ctx)
        val pair=Pairing("AVD",key="000102030405060708090a0b0c0d0e0f")
        require(store.pair().ssid in listOf("","AVD","KumoriCar"))
        store.save(pair)
        assertEquals(pair,store.pair())
        val a=inst.startActivitySync(Intent(ctx,MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) as MainActivity
        fun waitFor(name:String,check:()->Boolean) {
            repeat(150) {
                var ok=false
                inst.runOnMainSync { ok=check() }
                if(ok)return
                Thread.sleep(40)
            }
            fail("$name: ${a.note}, ${a.pilot?.error}, flags=${a.pilot?.status?.flags}")
        }
        val down=SystemClock.uptimeMillis()
        fun touch(action:Int,vararg points:Pair<Int,Int>) {
            inst.runOnMainSync {
                val d=a.deck
                val event=MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,points.size,
                    Array(points.size){ MotionEvent.PointerProperties().apply{id=it;toolType=1} },
                    Array(points.size){ MotionEvent.PointerCoords().apply {
                        x=points[it].first*d.width/900f; y=points[it].second*d.height/400f; pressure=1f; size=1f
                    } },0,0,1f,1f,0,0,4098,0)
                d.dispatchTouchEvent(event)
                event.recycle()
            }
        }
        fun tap(p:Pair<Int,Int>) { touch(0,p); touch(1,p) }
        waitFor("unlocked"){a.pilot?.driving==true}
        Thread.sleep(120)
        val left=210 to 202
        val right=681 to 142
        touch(0,left)
        touch(261,left,right)
        Thread.sleep(160)
        assertTrue(a.pilot!!.input.r>0 && a.pilot!!.input.lift>0)
        touch(262,left,right)
        assertTrue(a.pilot!!.input.r>0 && a.pilot!!.input.lift==0)
        touch(1,left)
        tap(450 to 158)
        waitFor("combo"){a.pilot?.status?.action==1}
        touch(0,right)
        waitFor("manual"){a.pilot?.status?.action==0}
        assertNull(a.pilot!!.input.combo)
        touch(3,right)
        touch(0,left)
        Thread.sleep(100)
        assertTrue(a.pilot!!.input.r>0)
        touch(3,left)
        assertEquals(0,a.pilot!!.input.r)
        waitFor("re-unlocked"){a.pilot?.driving==true}
        val prior=a.pilot!!.sid
        Thread.sleep(150)
        touch(0,left)
        inst.runOnMainSync { inst.callActivityOnPause(a) }
        assertNull(a.pilot)
        Thread.sleep(300)
        inst.runOnMainSync { inst.callActivityOnResume(a) }
        waitFor("unlocked after returning"){a.pilot?.driving==true && a.pilot?.sid!=prior}
        assertEquals(0,a.pilot!!.input.r)
        inst.runOnMainSync { a.settings() }
        waitFor("opened settings"){a.panel?.isShowing==true}
        waitFor("locked in settings"){a.pilot?.ready==true}
        inst.runOnMainSync { a.test(1,10) }
        waitFor("trial"){a.pilot?.status?.testing==true}
        waitFor("trial timeout"){a.pilot?.ready==true && a.pilot?.input?.trial==0}
        inst.runOnMainSync { a.panel?.dismiss() }
        waitFor("unlocked after settings"){a.pilot?.driving==true}
    }
}


