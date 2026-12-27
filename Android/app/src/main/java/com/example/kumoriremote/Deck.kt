package com.example.kumoriremote

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.*
import android.view.MotionEvent
import android.view.View
import kotlin.math.*

private const val base=0xff0a111b.toInt()
private const val panel=0xff142231.toInt()
private const val line=0xff2b4256.toInt()
private const val mint=0xff60e6c2.toInt()
private const val gold=0xffffc370.toInt()
private const val ink=0xffe8f2ff.toInt()
private const val sub=0xff9bb2c8.toInt()
private const val red=0xffd93646.toInt()

@SuppressLint("ViewConstructor","ClickableViewAccessibility")
class Deck(val app:MainActivity):View(app) {
    private val paint=Paint(Paint.ANTI_ALIAS_FLAG)
    private val bold=Typeface.create("sans-serif-medium",Typeface.NORMAL)
    private data class Touch(val key:String,val x:Float,val y:Float,val start:Long,var valid:Boolean=true)
    private val fingers=mutableMapOf<Int,Touch>()
    private val separator=RectF(10f,61f,890f,62f)
    private val middle=RectF(299f,73f,601f,389f)
    private val zones=linkedMapOf<String,RectF>()
    private var gear=0
    private var choice=0
    private val pilot get()=app.pilot
    private val controls get()=pilot?.input
    private val profile get()=app.profile
    private val live get()=pilot?.driving==true
    private var dx=0f; private var dy=0f
    private var lastGrip=0L
    private val sx get()=width/900f
    private val sy get()=height/400f
    private fun held(k:String)=fingers.values.any{it.key==k && it.valid}
    fun cancelAll() {
        fingers.clear(); dx=0f; dy=0f
        controls?.reset()
        invalidate()
    }
    fun refresh() {
        if(!live && fingers.values.any{it.key in motion}) cancelAll()
        if(app.auto==AutoState.Off) {
            val turn=fingers.values.firstOrNull{it.valid && it.key in setOf("left","right")}
            if(live && turn!=null) controls?.yaw=turnSpeed(turn)
            if(live && controls?.spinMode!=true && app.gripContinuous) stepGrip()
        }
        invalidate()
    }
    private fun stepGrip() {
        val c=controls?:return
        val t=now()
        val hold=fingers.values.firstOrNull{it.valid && (it.key=="open"||it.key=="shut")}
        if(hold==null) { lastGrip=0; return }
        if(lastGrip==0L) { lastGrip=t; return }
        val dt=((t-lastGrip)/1000.0).coerceAtMost(0.1)
        lastGrip=t
        val target=if(hold.key=="open") profile.open else profile.shut
        val current=c.grip.takeIf{it!=HOLD}?:pilot?.status?.grip?.takeIf{it!=HOLD}?:profile.open
        val step=profile.gripRate*dt
        val next=if(target>current) minOf(current+step,target.toDouble()) else maxOf(current-step,target.toDouble())
        c.grip=next.roundToInt().coerceIn(profile.low,profile.high)
    }
    private fun turnSpeed(t:Touch)=((0.22+0.78*((now()-t.start)/850.0).coerceIn(0.0,1.0))*
        profile.turns[gear]).roundToInt().coerceAtLeast(1)*(if(t.key=="left")-1 else 1)
    private fun Canvas.box(r:RectF,color:Int,radius:Float=12f) {
        paint.style=Paint.Style.FILL; paint.color=color; drawRoundRect(r,radius,radius,paint)
    }
    private fun Canvas.label(msg:String,x:Float,y:Float,size:Float,color:Int=ink,limit:Float=900f) {
        paint.typeface=bold; paint.textAlign=Paint.Align.CENTER; paint.color=color
        paint.textSize=size
        if(paint.measureText(msg)>limit) paint.textSize*=limit/paint.measureText(msg)
        drawText(msg,x,y-(paint.ascent()+paint.descent())/2,paint)
    }
    private fun Canvas.key(k:String,x:Int,y:Int,w:Int,h:Int,msg:String,enabled:Boolean=true,
                           bg:Int=panel,fg:Int=ink,size:Float=16f) {
        val r=RectF(x.toFloat(),y.toFloat(),(x+w).toFloat(),(y+h).toFloat())
        if(enabled) zones[k]=r
        box(r,if(!enabled)panel else if(held(k))line else bg)
        label(msg,r.centerX(),r.centerY(),size,if(!enabled)0xff64788a.toInt() else if(held(k))ink else fg,w-10f)
    }
    private fun Canvas.stick(k:String,cx:Float,x:Float,y:Float,color:Int) {
        val cy=202f
        if(live) zones[k]=RectF(cx-135,95f,cx+135,307f)
        save(); translate(cx,cy)
        val scale=min(sx,sy)
        scale(scale/sx,scale/sy)
        paint.color=panel; drawCircle(0f,0f,101f,paint)
        paint.color=line; paint.style=Paint.Style.STROKE; paint.strokeWidth=1.5f
        drawCircle(0f,0f,100f,paint); drawCircle(0f,0f,66f,paint)
        drawLine(-90f,0f,90f,0f,paint); drawLine(0f,-90f,0f,90f,paint)
        paint.style=Paint.Style.FILL
        for(i in 0..3) { box(RectF(-2f,-101f,2f,-90f),if(live)color else sub,2f); rotate(90f) }
        paint.color=if(live) color else line
        drawCircle(x*69,y*69,31f,paint)
        paint.color=base; drawCircle(x*69,y*69,23f,paint)
        paint.color=if(live)color else sub; drawCircle(x*69,y*69,6f,paint)
        restore()
    }
    override fun onDraw(canvas:Canvas)=with(canvas) {
        drawColor(base); scale(sx,sy); zones.clear()
        val p=pilot; val s=p?.status; val c=controls
        val active=live
        val spin=active && c?.spinMode==true
        val t=s?.remaining
        val fault=listOf("正常","电源","驱动","编码器","惯导","看门狗","时序","舵机","其他")
        val message=when {
            s==null -> app.note
            s.fault!=0 -> "故障 · "+(fault.getOrNull(s.fault)?:s.fault)
            p.pending>=0 -> "等待主控确认"
            !s.mine -> "等待原控制权释放"
            p.error!="" -> p.error
            !p.matched -> "校准参数待同步"
            active -> "已解锁"
            !s.still -> "等待停稳"
            s.mode==2 -> "台架 · 已锁定"
            s.mode==0 -> "只读监测"
            else -> "正在解锁…"
        }
        label("KUMORI",58f,28f,20f,mint)
        key("wifi",115,6,73,46,"Wi-Fi",true,if(!app.bt)line else panel,if(!app.bt)mint else sub)
        key("bt",194,6,75,46,"HC-05",true,if(app.bt)line else panel,if(app.bt)mint else sub)
        label(message,350f,22f,16f,if(active)mint else gold,150f)
        label(if(s==null)"PCB3   /   V2" else "${p.rtt} ms   ·   "+if(profile.lqr)"LQR" else "PD",350f,42f,12f,sub,150f)
        label(if(t==null)"--:--" else "%02d:%02d".format(t/60,t%60),468f,29f,24f)
        val autoOn=app.auto!=AutoState.Off
        key("gyro",500,6,90,46,"小陀螺",active && !autoOn,if(spin)red else panel,if(spin)Color.WHITE else gold,14f)
        key("auto",596,6,96,46,"自动模式",active||autoOn,if(autoOn)mint else panel,if(autoOn)base else gold,14f)
        key("settings",698,6,62,46,"设置",true)
        key("stop",766,5,126,49,"停止",true,red,Color.WHITE,19f)
        box(separator,line)
        if(autoOn) {
            drawAutoPanel()
            return@with
        }
        if(spin) {
            label("小陀螺  ·  前后",148f,82f,16f,red)
            key("fwd",10,96,276,118,"▲  前进",active,line,mint,26f)
            key("back",10,226,276,118,"▼  后退",active,line,mint,26f)
            label("自动旋转 · 舵机锁定",148f,366f,12f,gold)
        } else {
            label("底盘  /  平移",148f,82f,16f,mint)
            stick("drive",148f,dx,dy,mint)
        }
        if(spin) {
            box(RectF(614f,68f,890f,376f),panel,12f)
            label("舵机已锁定",752f,190f,24f,gold,240f)
            label("小陀螺模式禁止控制",752f,232f,14f,sub,250f)
        } else {
            key("gripmode",614,68,276,36,"夹爪模式："+if(app.gripContinuous)"连续" else "快速",true,
                if(app.gripContinuous)gold else panel,if(app.gripContinuous)base else gold,15f)
            key("up",614,110,135,80,"↑ 上升",active,panel,gold,20f)
            key("down",755,110,135,80,"↓ 下降",active,panel,gold,20f)
            key("spinL",614,198,135,80,"↶ 左旋",active,panel,gold,20f)
            key("spinR",755,198,135,80,"右旋 ↷",active,panel,gold,20f)
            key("open",614,292,135,84,"张开",active,line,gold,19f)
            key("shut",755,292,135,84,"夹紧",active,gold,base,19f)
        }
        box(middle,0xff101c2a.toInt(),18f)
        if(!spin) listOf("慢速","快速").forEachIndexed { i,v->
            key("g$i",309+144*i,83,138,43,v+" "+profile.caps[i]+"%",true,if(i==gear)mint else panel,if(i==gear)base else sub,15f)
        }
        if(spin) {
            label("小陀螺模式",450f,165f,22f,red)
            label("自动旋转 · 前进/后退直线",450f,202f,16f,ink,274f)
            label("舵机已锁定",450f,230f,14f,gold)
        } else {
            if(choice>=profile.combos.size) choice=0
            val combo=profile.combos.getOrNull(choice)
            val run=c?.combo
            key("prev",309,138,46,46,"‹",run==null && profile.combos.size>1,size=26f)
            key("play",361,138,178,46,when {
                run!=null -> "取消  ${run.name}  ${c.index+1}/${run.steps.size}"
                combo!=null -> "▶   "+combo.name
                else -> "未编排动作"
            },active && combo!=null,line,if(run==null)ink else gold)
            key("next",545,138,46,46,"›",run==null && profile.combos.size>1,size=26f)
            label("升降 ${c?.combo?.steps?.getOrNull(c.index)?.lift?:c?.lift?:0}%    转盘 ${c?.combo?.steps?.getOrNull(c.index)?.spin?:c?.spin?:0}%    夹爪 "+(s?.grip?.takeIf{it<=180}?.let{"$it°"}?:"—"),450f,207f,15f,ink,274f)
            label("指令值   ·   按住按钮点动",450f,228f,12f,sub)
            key("minus",309,245,65,48,"− 1°",active)
            key("plus",526,245,65,48,"+ 1°",active)
            key("edit",380,245,140,48,"校准与动作",true,line)
        }
        val btn=when {
            active -> if(spin) "小陀螺 · 运行中" else "驾驶中    /    ${if(app.bt)"蓝牙" else "Wi-Fi"}"
            s==null -> "连接车辆"
            s.clearable -> "检查后确认故障"
            s.mode==2 -> "进入台架调试"
            s.mode==0 -> "只读监测"
            else -> "正在解锁…"
        }
        val k=when {s==null->"connect"; s.clearable->"clear"; s.mode==2->"editBench"; else->"idle"}
        key(k,309,311,282,65,btn,!active && k!="idle" && (s==null || s.clearable || p.ready && s.mode!=0),mint,base,19f)
        if(!spin) {
            key("left",10,321,135,67,"↶   左转",active,line,mint,19f)
            key("right",151,321,135,67,"右转   ↷",active,line,mint,19f)
        }
    }
    private fun Canvas.drawAutoPanel() {
        val state=app.auto
        val seg=app.autoSeg
        val on=live
        box(RectF(10f,73f,890f,389f),panel,18f)
        label("自动模式",450f,102f,22f,mint)
        val lines=when(state) {
            AutoState.WaitCal -> listOf("A 出发车头朝右，B 出发车头朝左","每次手动摆正后按“已校准”")
            AutoState.Choose -> listOf("请选择出发点","A 朝右发车  ·  B 朝左发车")
            AutoState.Running -> listOf("正在执行  "+if(seg==0) "A → B" else "B → A","")
            AutoState.ResetWait -> listOf("已停止 · 请重新摆放小车","摆正后按“已校准”重新选路")
            AutoState.Done -> listOf((if(seg==0) "A → B" else "B → A")+"  完成","返程前请手动调头，摆正后按“已校准”")
            else -> emptyList()
        }
        lines.forEachIndexed { i,v-> if(v.isNotEmpty()) label(v,330f,150f+i*26f,16f,ink,560f) }
        if(state==AutoState.Running) {
            val run=controls?.route
            val status=pilot?.status
            val txt=if(run==null || status==null || status.routeId!=run.id) "等待主控确认" else {
                val target=if(status.routePhase<=RoutePhase.Coast) run.config.forwardMm else 700
                "${status.routePhase.label}   ${status.routeMm} / $target mm"
            }
            label(txt,330f,207f,19f,gold,560f)
            key("autoreset",40,250,540,110,"自动段复位",true,red,Color.WHITE,24f)
        } else {
            if(!on) label("等待连接/解锁…",330f,210f,15f,gold,560f)
            when(state) {
                AutoState.WaitCal, AutoState.ResetWait, AutoState.Done ->
                    key("autocal",40,250,540,110,"已校准",on,mint,base,24f)
                AutoState.Choose -> {
                    key("autoAB",40,250,255,110,"A → B",on,mint,base,24f)
                    key("autoBA",320,250,255,110,"B → A",on,mint,base,24f)
                }
                else -> {}
            }
            key("autoreset",620,300,260,76,"自动段复位",true,red,Color.WHITE,18f)
        }
        if(state==AutoState.WaitCal || state==AutoState.Choose || state==AutoState.Running) {
            val plan=controls?.route?.config ?: app.storage.auto()
            label("前进 ${plan.forwardMm} mm   ·   停稳   ·   车身右移 700 mm",330f,378f,12f,sub,560f)
        }
    }
    private val motion=setOf("drive","fwd","back","left","right","up","down","spinL","spinR","open","shut","minus","plus","play")
    private fun move(t:Touch,x:Float,y:Float) {
        val c=controls
        if(!t.valid) return
        if(live && c!=null && t.key=="drive") {
            val a=(x-148)*sx
            val b=(y-202)*sy
            val d=hypot(a,b)
            val k=((d/(82*min(sx,sy))-.09f)/.91f).coerceIn(0f,1f)
            val x1=a/d.coerceAtLeast(1f)*k; val y1=b/d.coerceAtLeast(1f)*k
            dx=x1; dy=y1
            val gain=k.pow(profile.curve/100f-1)*profile.caps[gear]
            c.f=(-dy*gain).roundToInt(); c.r=(dx*gain).roundToInt()
        } else if(zones[t.key]?.contains(x,y)!=true) {
            t.valid=false
            if(t.key=="left" || t.key=="right") c?.yaw=0
            else if(t.key=="up" || t.key=="down") c?.lift=0
            else if(t.key=="spinL" || t.key=="spinR") c?.spin=0
        }
    }
    override fun onTouchEvent(e:MotionEvent):Boolean {
        val i=e.actionIndex
        val id=e.getPointerId(i)
        val x=e.getX(i)/sx; val y=e.getY(i)/sy
        when(e.actionMasked) {
            MotionEvent.ACTION_CANCEL -> app.stop()
            MotionEvent.ACTION_DOWN,MotionEvent.ACTION_POINTER_DOWN -> {
                val k=zones.entries.firstOrNull{it.value.contains(x,y)}?.key?:return true
                if(k=="stop") { app.stop(); return true }
                if(held(k)) return true
                if(k in setOf("fwd","back") && (held("fwd")||held("back"))) return true
                if(k in setOf("left","right") && (held("left")||held("right"))) return true
                if(k in setOf("up","down") && (held("up")||held("down"))) return true
                if(k in setOf("spinL","spinR") && (held("spinL")||held("spinR"))) return true
                if(k in setOf("open","shut") && (held("open")||held("shut"))) return true

                val t=Touch(k,x,y,now()); fingers[id]=t
                val c=controls
                if(k in motion && live && c!=null) {
                    if(k in setOf("up","down","spinL","spinR","shut","open","plus","minus") && c.combo!=null) c.manual()
                    when(k) {
                        "fwd","back" -> {
                            c.r=0; c.yaw=0
                            val full=profile.caps.last().coerceIn(1,100)
                            c.f=if(k=="fwd") full else -full
                        }
                        "left","right" -> c.yaw=turnSpeed(t)
                        "up" -> c.lift=100
                        "down" -> c.lift=-100
                        "spinL" -> c.spin=-100
                        "spinR" -> c.spin=100
                        "open","shut" -> if(app.gripContinuous) {
                            c.grip=c.grip.takeIf{it!=HOLD}?:pilot?.status?.grip?.takeIf{it!=HOLD}?:profile.open
                            lastGrip=now()
                        } else c.grip=if(k=="open") profile.open else profile.shut
                        "minus","plus" -> {
                            val last=c.grip.takeIf{it!=HOLD}?:pilot?.status?.grip?.takeIf{it!=HOLD}?:profile.open
                            c.grip=(last+if(k=="plus")1 else -1).coerceIn(profile.low,profile.high)
                        }
                        "play" -> if(c.combo!=null) c.manual() else if(fingers.values.none{it.key in setOf("up","down","spinL","spinR","shut","open","plus","minus")})
                            profile.combos.getOrNull(choice)?.let(c::play)
                    }
                    move(t,x,y); app.pump()
                }
            }
            MotionEvent.ACTION_MOVE -> for(j in 0 until e.pointerCount)
                fingers[e.getPointerId(j)]?.let{move(it,e.getX(j)/sx,e.getY(j)/sy)}
            MotionEvent.ACTION_UP,MotionEvent.ACTION_POINTER_UP -> {
                val t=fingers.remove(id)?:return true
                val c=controls
                when(t.key) {
                    "drive" -> { dx=0f; dy=0f; c?.r=0; c?.f=0 }
                    "fwd","back" -> c?.f=0
                    "up","down" -> c?.lift=0
                    "spinL","spinR" -> c?.spin=0
                    "left","right" -> c?.yaw=0
                    else -> if(t.valid && zones[t.key]?.contains(x,y)==true) when(t.key) {
                        "wifi","bt" -> app.select(t.key=="bt")
                        "clear" -> app.confirm(CLEAR)
                        "edit","settings","editBench" -> app.settings()
                        "gripmode" -> {
                            app.gripContinuous=!app.gripContinuous
                            app.storage.saveGripContinuous(app.gripContinuous)
                        }
                        "gyro" -> {
                            val ctrl=controls
                            if(live && ctrl!=null && app.auto==AutoState.Off) {
                                ctrl.spinMode=!ctrl.spinMode
                                ctrl.manual()
                                ctrl.f=0; ctrl.r=0; ctrl.yaw=0
                                dx=0f; dy=0f
                                fingers.clear()
                                app.pump()
                            }
                        }
                        "auto" -> app.toggleAuto()
                        "autocal" -> app.autoCalibrate()
                        "autoAB" -> app.autoStart(0)
                        "autoBA" -> app.autoStart(1)
                        "autoreset" -> app.autoReset()
                        "connect" -> app.connectButton()
                        "prev","next" -> choice=(choice+profile.combos.size+if(t.key=="prev")-1 else 1)%profile.combos.size.coerceAtLeast(1)
                        "g0","g1","g2" -> {
                            gear=t.key.last().digitToInt()
                            if(live && c!=null) {
                                val gain=hypot(dx,dy).pow(profile.curve/100f-1)*profile.caps[gear]
                                c.f=(-dy*gain).roundToInt(); c.r=(dx*gain).roundToInt()
                            }
                        }
                    }
                }
                if(t.key in motion) app.pump()
            }
        }
        invalidate()
        return true
    }
}


