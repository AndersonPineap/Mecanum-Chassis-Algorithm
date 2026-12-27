package com.example.kumoriremote

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import org.json.JSONArray
import org.json.JSONObject
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

private fun JSONObject.num(k:String)=get(k) as Int
private fun JSONArray.ints()=(0 until length()).map {get(it) as Int}
fun Profile.json():JSONObject {
    val items=JSONArray()
    for(c in combos) {
        val steps=JSONArray()
        for(s in c.steps) steps.put(JSONObject().put("lift",s.lift).put("spin",s.spin).put("angle",s.grip).put("ms",s.ms))
        items.put(JSONObject().put("name",c.name).put("steps",steps))
    }
    return JSONObject().put("format",1).put("liftNeutralUs",neutralA).put("spinNeutralUs",neutralB)
        .put("liftLimit",maxA).put("spinLimit",maxB).put("inverted",reverse)
        .put("minAngle",low).put("maxAngle",high).put("open",open).put("close",shut)
        .put("translation",JSONArray(caps)).put("rotation",JSONArray(turns)).put("curve",curve)
        .put("lqr",lqr).put("gripRate",gripRate).put("actions",items)
}
fun parseProfile(text:String):Profile {
    val reader=org.json.JSONTokener(text)
    val j=reader.nextValue() as JSONObject
    require(reader.nextClean()=='\u0000' && j.num("format")==1 && (j.length()==15 || j.length()==16))
    val items=j.getJSONArray("actions")
    val combos=(0 until items.length()).map {i->
        val c=items.getJSONObject(i)
        val steps=c.getJSONArray("steps")
        require(c.length()==2)
        Combo(c.get("name") as String,(0 until steps.length()).map { k->
            val s=steps.getJSONObject(k)
            require(s.length()==4)
            Step(s.num("lift"),s.num("spin"),s.num("angle"),s.num("ms"))
        })
    }
    val capsRaw=j.getJSONArray("translation").ints()
    val turnsRaw=j.getJSONArray("rotation").ints()
    val caps=if(capsRaw.size==3) listOf(capsRaw[0],100) else capsRaw
    val turns=if(turnsRaw.size==3) listOf(turnsRaw[0],turnsRaw[2]) else turnsRaw
    val oldHigh=j.num("maxAngle")
    val oldShut=j.num("close")
    val oldRate=if(j.has("gripRate")) j.num("gripRate") else 60
    val upgradeDefaults=oldHigh==150 && oldShut==115 && oldRate==60
    return Profile(j.num("liftNeutralUs"),j.num("spinNeutralUs"),j.num("liftLimit"),j.num("spinLimit"),
        j.num("inverted"),j.num("minAngle"),if(upgradeDefaults) 170 else oldHigh,j.num("open"),
        if(upgradeDefaults) 170 else oldShut,caps,turns,j.num("curve"),
        j.get("lqr") as Boolean,combos,if(upgradeDefaults) 100 else oldRate).validate()
}
class Storage(ctx:Context) {
    private val prefs=ctx.getSharedPreferences("car",Context.MODE_PRIVATE)
    fun profile()=prefs.getString("profile",null)?.let(::parseProfile)?:Profile()
    fun save(p:Profile) { prefs.edit().putString("profile",p.validate().json().toString()).apply() }
    fun gripContinuous()=prefs.getBoolean("gripContinuous",false)
    fun saveGripContinuous(v:Boolean) { prefs.edit().putBoolean("gripContinuous",v).apply() }
    fun auto():AutoConfig=runCatching {
        AutoConfig(
            wheelbase=prefs.getInt("autoWheelbase",190),
            wheelDia=prefs.getInt("autoWheelDia",80),
            fwdSpeed=prefs.getInt("autoFwdSpeed",30),
            strafeSpeed=prefs.getInt("autoStrafeSpeed",30),
            fwdTrim=prefs.getInt("autoFwdTrim",100),
            strafeTrim=prefs.getInt("autoStrafeTrim",100)
        ).validate()
    }.getOrElse { AutoConfig() }
    fun saveAuto(c:AutoConfig) {
        val v=c.validate()
        prefs.edit().putInt("autoWheelbase",v.wheelbase).putInt("autoWheelDia",v.wheelDia)
            .putInt("autoFwdSpeed",v.fwdSpeed).putInt("autoStrafeSpeed",v.strafeSpeed)
            .putInt("autoFwdTrim",v.fwdTrim).putInt("autoStrafeTrim",v.strafeTrim).apply()
    }
    private fun secret():SecretKey {
        val store=KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        return store.getKey("pcb3",null) as? SecretKey ?:
            KeyGenerator.getInstance("AES","AndroidKeyStore").apply {
                init(KeyGenParameterSpec.Builder("pcb3",KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes("GCM").setEncryptionPaddings("NoPadding").build())
            }.generateKey()
    }
    fun save(p:Pairing) {
        val cipher=Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE,secret())
        val bytes=JSONArray(listOf(p.ssid,p.password,p.mac,p.key)).toString().toByteArray()
        val data=cipher.iv+cipher.doFinal(bytes)
        prefs.edit().putString("pair",Base64.encodeToString(data,Base64.NO_WRAP)).apply()
    }
    fun pair():Pairing {
        val data=Base64.decode(prefs.getString("pair",null)?:return Pairing(),Base64.NO_WRAP)
        val cipher=Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.DECRYPT_MODE,secret(),GCMParameterSpec(128,data.copyOf(12)))
        val a=JSONArray(String(cipher.doFinal(data,12,data.size-12)))
        val d=Pairing()
        val p=Pairing(a.getString(0),a.getString(1),a.getString(2),a.getString(3))
        return p.copy(ssid=p.ssid.ifBlank{d.ssid},password=p.password.ifBlank{d.password},key=p.key.ifBlank{d.key})
    }
}
