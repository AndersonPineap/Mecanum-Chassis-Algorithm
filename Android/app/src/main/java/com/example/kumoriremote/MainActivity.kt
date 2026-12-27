package com.example.kumoriremote

import android.Manifest.permission.*
import android.app.*
import android.content.Intent
import android.content.pm.PackageManager
import android.os.*
import android.view.*
import android.widget.*
import kotlin.concurrent.thread

@Suppress("DEPRECATION")
class MainActivity:Activity() {
    internal lateinit var deck:Deck
    lateinit var storage:Storage
    var pair=Pairing()
    var profile=Profile()
    var bt=false
    var gripContinuous=false
    var auto=AutoState.Off
    var autoSeg=-1
    var autoPhases:List<AutoPhase> = emptyList()
    var autoIndex=0
    var autoPhaseStart=0L
    private var autoApplied=-1
    private var autoBeepUntil=0L
    var pilot:Pilot?=null
    var note="请配置车辆"
    private var radio:Radio?=null
    private var foreground=false
    private var retry=0L
    private var started=0L
    private var due=0L
    private var permissionAsked=false
    private var trialStart=0L
    private var fileBusy=false
    var panel:Settings?=null
    override fun onCreate(state:Bundle?) {
        super.onCreate(state)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        window.setDecorFitsSystemWindows(false)
        storage=Storage(this)
        runCatching { profile=storage.profile(); pair=storage.pair() }.onFailure { note="请检查本地配置" }
        gripContinuous=storage.gripContinuous()
        deck=Deck(this)
        val root=FrameLayout(this)
        root.setBackgroundColor(0xff0a111b.toInt())
        root.addView(deck)
        root.setOnApplyWindowInsetsListener { v,w->
            val inset=w.getInsets(WindowInsets.Type.displayCutout() or WindowInsets.Type.systemBars())
            v.setPadding(inset.left,inset.top,inset.right,inset.bottom)
            w
        }
        setContentView(root)
    }
    private fun full() {
        window.insetsController?.apply {
            systemBarsBehavior=WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            hide(WindowInsets.Type.systemBars())
        }
    }
    override fun onWindowFocusChanged(hasFocus:Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if(hasFocus) full() else if(::deck.isInitialized) {
            if(pilot?.driving==true || pilot?.pending==UNLOCK || (pilot?.input?.trial?:0)>0) stop()
            deck.cancelAll()
        }
    }
    override fun onResume() {
        super.onResume(); foreground=true; full()
        deck.removeCallbacks(loop)
        deck.post(loop)
    }
    override fun onPause() {
        foreground=false; deck.removeCallbacks(loop)
        if(pilot!=null) disconnect()
        deck.cancelAll()
        super.onPause()
    }
    override fun onDestroy() {
        panel?.dismiss()
        panel=null
        super.onDestroy()
    }
    override fun onStop() { disconnect(); super.onStop() }
    fun toast(s:String)=Toast.makeText(this,s,Toast.LENGTH_SHORT).show()
    private fun disconnect() {
        pilot?.command(RELEASE,now())
        pilot?.expire(); pilot=null
        deck.cancelAll()
        radio?.close(); radio=null
        note="已断开"; retry=now()+500
    }
    fun stop() {
        deck.cancelAll()
        pilot?.stop(now())
    }
    fun select(useBt:Boolean) {
        disconnect(); bt=useBt; retry=0; permissionAsked=false
        if(!configured()) settings()
    }
    fun connectButton() {
        if(configured()) select(bt) else settings()
    }
    private fun configured()=pair.key.length==32 && (bt || pair.virtual || pair.ssid.isNotBlank() && pair.password.length>=8)
    private fun connect() {
        val perms=if(bt) listOf(BLUETOOTH_CONNECT) else buildList {
            if(Build.VERSION.SDK_INT>=37) add("android.permission.ACCESS_LOCAL_NETWORK")
            if(Build.VERSION.SDK_INT>=33) add(NEARBY_WIFI_DEVICES) else {
                add(ACCESS_FINE_LOCATION); add(ACCESS_COARSE_LOCATION)
            }
        }
        if(perms.any {checkSelfPermission(it)!=PackageManager.PERMISSION_GRANTED}) {
            note="请允许附近设备权限"
            if(!permissionAsked) { permissionAsked=true; requestPermissions(perms.toTypedArray(),1) }
            return
        }
        note=if(bt)"正在连接 HC-05" else "正在请求热点"
        started=now()
        lateinit var link:Radio
        link=Radio(this,pair,bt,{
            if(radio===link) {
                started=now(); due=0L
                note="等待主控 · 请核对密钥"
                pilot=Pilot(if(bt)2 else 1,pair.key.unhex(),profile,link::send)
            }
        },{ frame ->
            if(foreground && radio===link) {
                val time=now()
                pilot?.receive(frame,time)
                // Still on the foreground UI thread. Do not wait another display tick
                // before sending the first INPUT or a BT lease renewal.
                if(bt) pump(time)
            }
        },
        { if(radio===link) lost(it) })
        radio=link
        runCatching { link.open() }.onFailure { lost("检查无线开关和权限") }
    }
    private fun lost(reason:String) {
        disconnect()
        retry=now()+if(bt)3000 else 1600
        note="$reason · 重连"
    }
    fun pump(time:Long=now()) {
        val p=pilot?:return
        if(!foreground || !window.decorView.hasWindowFocus() && panel==null) return
        if(p.input.trial!=0 && time-trialStart>=if(p.input.trial==4)2800 else 850) {
            stop()
            return
        }
        p.pulse(time); due=time+if(bt)16L else 32L
    }
    private val loop=object:Runnable {
        override fun run() {
            if(!foreground) return
            val time=now()
            autoTick(time)
            if(radio==null && configured() && time>=retry) connect()
            val p=pilot
            if(radio!=null && p==null && time-started>30000) lost("连接超时")
            if(p!=null) {
                p.auto=panel==null
                if(p.failed || p.status==null && time-started>5000) lost("主控无有效应答")
                else if(time>=due) pump()
            }
            deck.refresh()
            panel?.refresh()
            deck.postDelayed(this,16L)
        }
    }
    fun test(channel:Int,value:Int) {
        val p=pilot?:return toast("请先连接车辆")
        val s=p.status?:return
        if(!p.ready || p.input.trial!=0 || s.mode==0 || s.remaining!=0 || channel==4 && !s.bench)
            return toast("需停稳锁定、配置一致、无比赛许可，点动另需台架许可")
        p.input.trial=channel; p.input.value=value
        trialStart=now(); pump()
    }
    fun confirm(op:Int) {
        val old=pilot?:return
        AlertDialog.Builder(this).setTitle(if(op==END)"结束本轮并撤销剩余许可？" else "已在现场检查并排除故障？")
            .setNegativeButton("取消",null).setPositiveButton("确认"){_,_->
                if(pilot===old) old.command(op,now())
            }.show()
    }
    fun toggleAuto() {
        if(auto!=AutoState.Off) { exitAuto(); return }
        deck.cancelAll()
        autoSeg=-1; autoPhases=emptyList(); autoIndex=0; autoApplied=-1
        auto=AutoState.WaitCal
        autoBeepUntil=now()+7000
        pilot?.let { p -> p.input.reset(); if(p.driving || p.pending==UNLOCK) p.stop(now()) }
        deck.invalidate()
    }
    fun exitAuto() {
        deck.cancelAll()
        auto=AutoState.Off; autoPhases=emptyList(); autoIndex=0; autoApplied=-1; autoSeg=-1
        autoBeepUntil=0
        pilot?.input?.reset()
        if(pilot?.driving==true || pilot?.pending==UNLOCK) pilot?.stop(now())
        deck.invalidate()
    }
    fun autoCalibrate() {
        when(auto) {
            AutoState.WaitCal, AutoState.Done -> { auto=AutoState.Choose; deck.cancelAll(); deck.invalidate() }
            AutoState.ResetWait -> if(autoSeg>=0) autoStart(autoSeg) else { auto=AutoState.Choose; deck.invalidate() }
            else -> {}
        }
    }
    fun autoStart(seg:Int) {
        val p=pilot ?: return
        if(!p.driving) { toast("等待解锁后再开始"); return }
        deck.cancelAll()
        p.input.reset()
        autoSeg=seg
        autoPhases=AutoPlan.build(seg,storage.auto(),profile.turns.last())
        autoIndex=0; autoApplied=-1; autoPhaseStart=now()
        auto=AutoState.Running
        autoTick(autoPhaseStart)
        deck.invalidate()
    }
    fun autoReset() {
        val had=autoSeg>=0
        deck.cancelAll()
        pilot?.input?.reset()
        autoPhases=emptyList(); autoIndex=0; autoApplied=-1
        auto=if(had) AutoState.ResetWait else AutoState.WaitCal
        stop()
        deck.invalidate()
    }
    private fun autoTick(time:Long) {
        pilot?.input?.let { it.warn = auto!=AutoState.Off && time<autoBeepUntil }
        if(auto!=AutoState.Running) return
        val p=pilot
        if(p==null || !p.driving || panel!=null || (p.status?.fault?:0)!=0) { autoReset(); return }
        if(autoPhases.isEmpty()) { auto=AutoState.Done; return }
        var elapsed=time-autoPhaseStart
        while(autoIndex<autoPhases.size && elapsed>=autoPhases[autoIndex].ms) {
            elapsed-=autoPhases[autoIndex].ms
            autoPhaseStart+=autoPhases[autoIndex].ms
            autoIndex++
        }
        if(autoIndex>=autoPhases.size) {
            p.input.f=0; p.input.r=0; p.input.yaw=0
            auto=AutoState.Done; autoApplied=-1
            pump(); deck.invalidate(); return
        }
        if(autoApplied!=autoIndex) {
            autoApplied=autoIndex
            val ph=autoPhases[autoIndex]
            p.input.f=ph.forward; p.input.r=0; p.input.yaw=ph.yaw
            pump()
        }
    }
    fun settings() {
        if(panel!=null) return
        deck.cancelAll()
        pilot?.let { p ->
            p.auto=false
            if(p.driving || p.pending==UNLOCK) p.stop(now())
        }
        panel=Settings(this).also{it.show()}
    }
    fun update(p:Profile,credentials:Pairing=pair) {
        p.validate()
        if(pair!=credentials) storage.save(credentials)
        storage.save(p)
        disconnect(); profile=p; pair=credentials
        permissionAsked=false; retry=now()+250
        toast("已保存 · 重新核对车端参数")
    }
    fun file(save:Boolean) {
        if(fileBusy) return
        val intent=Intent(if(save)Intent.ACTION_CREATE_DOCUMENT else Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE).setType(if(save)"application/json" else "*/*")
        if(save) intent.putExtra(Intent.EXTRA_TITLE,"Kumori-PCB3.json")
        runCatching { startActivityForResult(intent,if(save)41 else 42) }.onFailure { toast("找不到文件管理器") }
    }
    @Deprecated("Platform file picker")
    override fun onActivityResult(requestCode:Int,resultCode:Int,data:Intent?) {
        super.onActivityResult(requestCode,resultCode,data)
        if(resultCode!=RESULT_OK || requestCode !in 41..42) return
        val uri=data?.data?:return
        val before=profile
        fileBusy=true
        thread {
            val result=runCatching {
                if(requestCode==41) {
                    requireNotNull(contentResolver.openOutputStream(uri,"wt")).bufferedWriter().use {it.write(before.json().toString(2))}
                    null
                } else {
                    val bytes=ByteArray(65537)
                    var size=0
                    requireNotNull(contentResolver.openInputStream(uri)).use {
                        while(size<bytes.size) {
                            val n=it.read(bytes,size,bytes.size-size)
                            if(n<=0) break
                            size+=n
                        }
                    }
                    require(size<bytes.size)
                    parseProfile(String(bytes,0,size,Charsets.UTF_8))
                }
            }
            runOnUiThread {
                fileBusy=false
                if(!isDestroyed && !isFinishing) result.fold({ p->
                    if(p==null) toast("已导出，不含连接凭据")
                    else {
                        val a=profile.json(); val b=p.json()
                        val changes=b.keys().asSequence().filter {a[it].toString()!=b[it].toString()}
                            .joinToString("\n\n") { "$it   ${a[it]} → ${b[it]}" }
                        AlertDialog.Builder(this).setTitle("确认替换本机配置？")
                            .setMessage(changes.ifEmpty{"配置相同"}).setNegativeButton("取消",null)
                            .setPositiveButton("导入"){_,_-> if(pilot?.driving!=true) update(p) }.show()
                    }
                },{toast("文件读写失败或格式、范围错误，原配置已保留")})
            }
        }
    }
}




