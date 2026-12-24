package com.example.kumoriremote

import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothSocket
import android.content.Context
import android.net.*
import android.net.wifi.WifiNetworkSpecifier
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import java.net.*
import java.util.UUID
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicReference
import kotlin.concurrent.thread

fun now()=SystemClock.elapsedRealtime()
data class Pairing(val ssid:String="KumoriCar",val password:String="Kumori123",val mac:String="",
                   val key:String="637122942f1f7543ad0c15039b1a076e") {
    val virtual get()=BuildConfig.DEBUG && Build.FINGERPRINT.contains("generic") && ssid=="AVD" ||
        BuildConfig.DEBUG && Build.MODEL.contains("sdk_gphone") && ssid=="AVD"
}

@SuppressLint("MissingPermission") // MainActivity requests the selected transport's runtime grants.
class Radio(context:Context,val pair:Pairing,val bt:Boolean,
            val connected:()->Unit,val incoming:(ByteArray)->Unit,val problem:(String)->Unit) {
    private val cm=context.getSystemService(ConnectivityManager::class.java)
    private val adapter=context.getSystemService(BluetoothManager::class.java)?.adapter
    private val ui=Handler(Looper.getMainLooper())
    private val writer=Executors.newSingleThreadExecutor()
    @Volatile private var closed=false
    @Volatile private var socket:DatagramSocket?=null
    @Volatile private var rf:BluetoothSocket?=null
    private var callback:ConnectivityManager.NetworkCallback?=null
    private fun post(f:()->Unit) { ui.post { if(!closed) f() } }
    private fun fail(reason:String)=post { problem(reason) }
    private fun worker(body:()->Unit) {
        thread(isDaemon=true) { try { body() } catch(_:Exception) { fail(if(bt)"蓝牙断开，请检查配对" else "网络断开") } }
    }
    fun open() {
        when {
            bt -> worker {
                val device=adapter?.bondedDevices?.singleOrNull { it.address.equals(pair.mac,true) ||
                    (pair.mac.isBlank() && it.name=="HC-05") }
                if(device==null) { fail("请配对并选择 HC-05"); return@worker }
                val s=device.createRfcommSocketToServiceRecord(UUID.fromString("00001101-0000-1000-8000-00805F9B34FB"))
                rf=s
                if(closed) { s.close(); return@worker }
                s.connect()
                post(connected)
                val frame=ByteArray(48)
                var count=0
                while(!closed) {
                    val v=s.inputStream.read()
                    if(v<0) throw java.io.EOFException()
                    if(count<48) frame[count]=v.toByte()
                    count=(count+1).coerceAtMost(49)
                    if(v==0) {
                        if(count==48) { val copy=frame.clone(); post { incoming(copy) } }
                        count=0
                    }
                }
            }
            pair.virtual -> udp(null)
            else -> {
                val spec=WifiNetworkSpecifier.Builder().setSsid(pair.ssid).setWpa2Passphrase(pair.password).build()
                val req=NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
                    .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET).setNetworkSpecifier(spec).build()
                val cb=object:ConnectivityManager.NetworkCallback() {
                    override fun onAvailable(network:Network) { if(!closed) udp(network) }
                    override fun onLost(network:Network)=fail("热点断开")
                    override fun onUnavailable()=fail("热点不可用或未批准")
                }
                callback=cb
                cm.requestNetwork(req,cb,25000)
            }
        }
    }
    private fun udp(network:Network?)=worker {
        val s=DatagramSocket()
        socket=s
        if(closed) { s.close(); return@worker }
        network?.bindSocket(s)
        s.connect(InetAddress.getByName(if(network==null)"10.0.2.2" else "192.168.4.1"),4073)
        post(connected)
        while(!closed) {
            val p=DatagramPacket(ByteArray(64),64)
            s.receive(p)
            if(p.length==48) { val copy=p.data.copyOf(48); post { incoming(copy) } }
        }
    }
    private val latest=AtomicReference<ByteArray?>()
    fun send(data:ByteArray) {
        if(closed) return
        if(latest.getAndSet(data)==null) writer.execute {
            val p=latest.getAndSet(null)?:return@execute
            try {
                if(bt) rf?.outputStream?.write(p)
                else socket?.send(DatagramPacket(p,p.size))
            } catch(_:Exception) { fail("发送失败") }
        }
    }
    fun close() {
        if(closed) return
        closed=true
        // Give the final RELEASE a bounded opportunity. No retries after detaching.
        writer.shutdown()
        ui.postDelayed({
            runCatching { socket?.close() }
            runCatching { rf?.close() }
            callback?.let { runCatching { cm.unregisterNetworkCallback(it) } }
        },100)
    }
}
