package com.example.kumoriremote

import android.annotation.SuppressLint
import android.app.Dialog
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.text.InputType
import android.view.*
import android.widget.*

@SuppressLint("ClickableViewAccessibility","SetTextI18n")
class Settings(private val app:MainActivity):Dialog(app,android.R.style.Theme_Material_NoActionBar) {
    private fun dp(v:Int)=(v*context.resources.displayMetrics.density).toInt()
    private val tabs=listOf("车辆连接","底盘","舵机校准","组合动作","自动段","试动","备份")
    private val content=LinearLayout(context).apply { orientation=LinearLayout.VERTICAL }
    private val scroll=ScrollView(context)
    private val state=TextView(context)
    private var tab=0
    private val p get()=app.profile
    private val options=mutableListOf<Button>()
    private val mint=0xff60e6c2.toInt()
    private val dark=0xff0a111b.toInt()
    private val blue=0xff213448.toInt()
    private fun style(v:View,color:Int) {
        v.background=GradientDrawable().apply { setColor(color); cornerRadius=dp(10).toFloat() }
    }
    private fun row(parent:LinearLayout=content)=LinearLayout(context).also {
        parent.addView(it,LinearLayout.LayoutParams(-1,-2))
        it.gravity=Gravity.CENTER_VERTICAL
        it.isMotionEventSplittingEnabled=true
    }
    private fun <T:View> add(parent:LinearLayout,v:T,weight:Float=1f):T {
        val w=if(parent.orientation==LinearLayout.HORIZONTAL)0 else -1
        val lp=LinearLayout.LayoutParams(w,-2,if(w==0)weight else 0f)
        lp.setMargins(dp(4),dp(3),dp(4),dp(3)); parent.addView(v,lp)
        return v
    }
    private fun label(msg:String,parent:LinearLayout=content)=add(parent,TextView(context).apply {
        text=msg; textSize=15f; setTextColor(0xffc2d2e4.toInt()); setPadding(dp(4),dp(6),0,dp(5))
    })
    private fun button(msg:String,parent:LinearLayout=content,color:Int=blue,action:()->Unit)=
        add(parent,Button(context).apply {
            text=msg; isAllCaps=false; textSize=15f; minHeight=dp(46)
            setTextColor(if(color==mint)dark else Color.WHITE)
            setPadding(dp(4),dp(5),dp(4),dp(5)); style(this,color)
            setOnClickListener {
                runCatching(action).onFailure { app.toast("请核对输入范围、夹爪预设和组合动作") }
            }
        })
    private fun field(parent:LinearLayout,title:String,value:Any,secret:Boolean=false):EditText {
        val col=add(parent,LinearLayout(context).apply {orientation=LinearLayout.VERTICAL})
        label(title,col)
        return add(col,EditText(context).apply {
            setSingleLine()
            inputType=when {
                value is Number -> InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_SIGNED
                secret -> InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
                else -> InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            }
            setText(value.toString()); textSize=17f; setTextColor(Color.WHITE)
            setPadding(dp(10),dp(10),dp(10),dp(10)); style(this,blue)
        })
    }
    private fun EditText.num()=text.toString().trim().toInt()
    private fun check(parent:LinearLayout,title:String,on:Boolean)=add(parent,CheckBox(context).apply{
        text=title; isChecked=on
    })
    init {
        window?.addFlags(WindowManager.LayoutParams.FLAG_SECURE or WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val root=LinearLayout(context).apply {
            orientation=LinearLayout.VERTICAL; setBackgroundColor(dark)
            setPadding(dp(18),dp(4),dp(18),dp(8))
        }
        val header=row(root)
        state.setTextColor(mint); state.textSize=15f; add(header,state,4f)
        button("停止",header,0xffd93646.toInt()){app.stop()}
        button("返回驾驶",header){dismiss()}
        val menu=row(root)
        tabs.forEachIndexed{i,v-> options+=button(v,menu){page(i)} }
        scroll.addView(content)
        root.addView(scroll,LinearLayout.LayoutParams(-1,0,1f))
        setContentView(root)
        setOnDismissListener {
            if((app.pilot?.input?.trial?:0)!=0) app.stop()
            app.panel=null
        }
        page(if(app.pair.key.isBlank())0 else 2)
    }
    fun refresh() {
        val pilot=app.pilot
        val s=pilot?.status
        val msg=when {
            s==null -> app.note
            s.fault!=0 -> "故障 ${s.fault}"
            pilot.error.isNotEmpty() -> pilot.error
            s.testing -> "试动中"
            !pilot.matched -> "等待同步"
            s.spin -> "小陀螺模式"
            !s.mine -> "其他链路占用"
            else -> "已锁定 · 参数一致"
        }
        val title="PCB3    /    $msg    ·    "+(if(app.bt)"HC-05" else "Wi-Fi")
        if(state.text!=title) state.text=title
    }
    private fun page(i:Int) {
        if((app.pilot?.input?.trial?:0)!=0) app.stop()
        tab=i
        options.forEachIndexed{k,b->style(b,if(i==k)mint else blue); b.setTextColor(if(i==k)dark else Color.WHITE)}
        content.removeAllViews(); scroll.scrollTo(0,0)
        when(i) {
            0 -> connections()
            1 -> drive()
            2 -> servos()
            3 -> {
                label("最多 12 组，左右箭头切换。保存前请先核准安全行程。")
                p.combos.forEachIndexed{k,c->
                    val r=row()
                    button("${c.name}   ·   ${c.steps.size} 步",r){editor(k,c)}
                    button("删除",r){save(p.copy(combos=p.combos.filterIndexed{j,_->j!=k}))}
                }
                if(p.combos.size<12) button("＋ 新建动作"){editor(-1,Combo("",listOf(Step())))}
            }
            4 -> auto()
            5 -> tests()
            6 -> {
                label("备份包含舵机、档位、曲线、航向模式和动作。连接密码、认证密钥和比赛许可不会导出。")
                button("导出 JSON"){dismiss(); app.file(true)}
                button("从 JSON 恢复"){dismiss(); app.file(false)}
            }
        }
    }
    private fun save(config:Profile) { app.update(config); dismiss() }
    private fun connections() {
        val a=app.pair
        val r=row()
        val name=field(r,"热点名称 · 如 KumoriCar",a.ssid)
        val pass=field(r,"热点密码 · 8–63 位",a.password,true)
        val r2=row()
        val mac=field(r2,"HC-05 地址 · 唯一同名已配对设备可留空",a.mac)
        val key=field(r2,"主控密钥 · 32 位十六进制",a.key,true)
        button("保存连接参数",color=mint) {
            val v=Pairing(name.text.toString().trim(),pass.text.toString(),mac.text.toString().trim().uppercase(),key.text.toString().trim())
            if(runCatching { v.key.unhex() }.isFailure || !v.virtual && v.ssid.isNotBlank() &&
                (v.ssid.length>32 || v.password.length !in 8..63) ||
                v.mac.isNotEmpty() && !android.bluetooth.BluetoothAdapter.checkBluetoothAddress(v.mac))
                app.toast("请核对热点、蓝牙地址和 32 位主控密钥")
            else { app.update(p,v); dismiss() }
        }
        label("蓝牙需先在系统配对。主控密钥由固件负责人为本车生成，和热点密码不同。")
    }
    private fun drive() {
        val speed=row()
        val caps=p.caps.mapIndexed{i,v->field(speed,listOf("慢速","快速")[i]+" 平移 %",v)}
        val yaw=row()
        val turns=p.turns.mapIndexed{i,v->field(yaw,listOf("慢速","快速")[i]+" 旋转 %",v)}
        val curveRow=row()
        val curve=field(curveRow,"响应指数 ×100  ·  100–300",p.curve)
        val lqr=check(curveRow,"LQR 航向（关闭为 PD）",p.lqr)
        button("保存底盘参数",color=mint){
            save(p.copy(caps=caps.map{it.num()},turns=turns.map{it.num()},curve=curve.num(),lqr=lqr.isChecked))
        }
    }
    private fun servos() {
        label("连续舵机停转脉宽 1300–1700 μs，限速 1–100%。夹爪连续速度用于主页“连续”模式：按住张开/夹紧每秒转动设定角度。先保存，等待同步后再进入试动。")
        val a=row()
        val na=field(a,"升降中位 μs",p.neutralA); val ma=field(a,"升降限速 %",p.maxA)
        val ra=check(a,"升降反向",p.reverse and 1!=0)
        val b=row()
        val nb=field(b,"转盘中位 μs",p.neutralB); val mb=field(b,"转盘限速 %",p.maxB)
        val rb=check(b,"转盘反向",p.reverse and 2!=0)
        val r=row()
        val min=field(r,"夹爪最小 °",p.low); val max=field(r,"最大 °",p.high)
        val open=field(r,"张开 °",p.open); val shut=field(r,"夹紧 °",p.shut)
        val g=row()
        val rate=field(g,"夹爪连续速度 °/s · 1–360",p.gripRate)
        val rc=check(g,"夹爪反向",p.reverse and 4!=0)
        button("保存舵机校准",color=mint){
            val mask=listOf(ra,rb,rc).mapIndexed{i,c-> if(c.isChecked)1 shl i else 0}.sum()
            save(p.copy(neutralA=na.num(),neutralB=nb.num(),maxA=ma.num(),maxB=mb.num(),reverse=mask,
                low=min.num(),high=max.num(),open=open.num(),shut=shut.num(),gripRate=rate.num()))
        }
    }
    private fun editor(index:Int,c:Combo) {
        content.removeAllViews()
        val name=field(row(),"名称 · 1–12 字",c.name)
        label("升降与转盘 −100 到 100%，夹爪填 255 保持。两轴填 0 且夹爪保持即为等待。")
        val list=add(content,LinearLayout(context).apply{orientation=LinearLayout.VERTICAL})
        val edits=mutableListOf<()->Step>()
        fun append(s:Step) {
            if(edits.size>=24) return
            val r=row(list)
            val a=field(r,"升降 %",s.lift); val b=field(r,"转盘 %",s.spin)
            val g=field(r,"夹爪 °",s.grip); val d=field(r,"100–3000 ms",s.ms)
            val read={Step(a.num(),b.num(),g.num(),d.num())}
            edits.add(read)
            button("移除此步",r){list.removeView(r); edits.remove(read)}
        }
        c.steps.forEach(::append)
        val r=row()
        button("＋ 添加步骤",r){append(Step())}
        button("保存动作",r,mint){
            val next=Combo(name.text.toString().trim(),edits.map{it()})
            val items=p.combos.toMutableList()
            if(index<0) items.add(next) else items[index]=next
            save(p.copy(combos=items))
        }
    }
    private fun hold(r:LinearLayout,title:String,channel:Int,value:()->Int) {
        val button=button(title,r){}
        var active=false
        button.setOnTouchListener { v,e->
            when(e.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    if(app.pilot?.input?.trial==0) {
                        runCatching{app.test(channel,value())}.onFailure {app.toast("请检查试动范围")}
                        active=app.pilot?.input?.trial==channel
                    } else app.toast("检查连接，每次仅允许一路")
                    if(active) { v.parent.requestDisallowInterceptTouchEvent(true); style(button,mint) }
                }
                MotionEvent.ACTION_MOVE -> if(active && (e.x<0||e.y<0||e.x>=v.width||e.y>=v.height)) {
                    active=false; app.stop(); style(button,blue)
                }
                MotionEvent.ACTION_CANCEL,MotionEvent.ACTION_UP -> {
                    if(active) app.stop()
                    active=false; style(button,blue)
                }
            }
            true
        }
    }
    private fun auto() {
        val c=app.storage.auto()
        label("自动段按场地固定坐标计算：A 框 x=2500~2600、y=100~300 mm，B 框 x=3400~3500、y=800~1000 mm。A 起点左前轮在 A 框右上角、车头朝右；B 起点右前轮在 B 框左上角、车头朝左。")
        val a=row()
        val wb=field(a,"轴距 mm · 100–600",c.wheelbase)
        val tr=field(a,"轮距 mm · 100–600",c.track)
        val dia=field(a,"轮径 mm · 20–200",c.wheelDia)
        val b=row()
        val fwd=field(b,"前进速度 % · 5–100",c.fwdSpeed)
        val turn=field(b,"旋转速度 % · 5–${app.profile.turns.last()}",c.turnSpeed.coerceAtMost(app.profile.turns.last()))
        val trim=field(b,"旋转时间修正 % · 50–200",c.turnTrim)
        val plan=AutoPlan.build(0,c,app.profile.turns.last())
        label("当前估算：右行 %.2f s → 右转 %.2f s → 下行 %.2f s → 右转 %.2f s（总约 %.1f s）".format(
            plan[0].ms/1000.0,plan[2].ms/1000.0,plan[4].ms/1000.0,plan[6].ms/1000.0,plan.sumOf{it.ms}/1000.0))
        button("保存自动段参数",color=mint) {
            val next=AutoConfig(wb.num(),tr.num(),dia.num(),fwd.num(),turn.num(),trim.num()).validate()
            app.storage.saveAuto(next)
            page(4)
            app.toast("已保存自动段参数")
        }
    }
    private fun tests() {
        label("请先撑起底盘、卸载并结束本轮。每次仅按住一路，连续舵机试动最多 0.85 秒，夹爪保持目标。")
        val fields=row()
        val percent=field(fields,"连续舵机试速 1–30%",10)
        val angle=field(fields,"夹爪 ${p.low}–${p.high}°",p.open)
        fun speed()=percent.num().also { require(it in 1..30) }
        for(k in 1..2) {
            val r=row()
            val axis=if(k==1)"升降" else "转盘"
            hold(r,"$axis 正向",k){speed()}; hold(r,"$axis 中位",k){0}; hold(r,"$axis 反向",k){-speed()}
        }
        val r=row()
        button("− 1°",r){angle.setText((angle.num()-1).coerceIn(p.low,p.high).toString())}
        hold(r,"按住试夹爪",3){angle.num().also{require(it in p.low..p.high)}}
        button("+ 1°",r){angle.setText((angle.num()+1).coerceIn(p.low,p.high).toString())}
        if(app.pilot?.status?.mode==2) {
            button("申请台架许可 · 60 秒"){app.pilot?.command(BENCH,now())}
            val wheels=row()
            listOf("左前","右前","左后","右后").forEachIndexed{i,title->hold(wheels,"点动 $title",4){i+1}}
        }
    }
}
