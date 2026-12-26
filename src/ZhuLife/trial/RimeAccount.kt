package co.heyin.xiaozhu.ime

import android.content.Context
import android.security.keystore.KeyProperties
import android.security.keystore.KeyProtection
import android.util.Base64
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.Mac
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.SecretKeySpec

internal object RimeAccount {
    private const val prefix="focus-rime-v1."
    private const val alias="trial.rime.paired.v1"
    private const val flags=Base64.URL_SAFE or Base64.NO_WRAP or Base64.NO_PADDING
    private fun store()=KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
    fun hasKey(): Boolean = try { store().containsAlias(alias) } catch (_: Exception) { false }
    fun install(encoded:String) {
        val bytes=Base64.decode(encoded,flags)
        require(bytes.size==32)
        val mac=Mac.getInstance("HmacSHA256")
        mac.init(SecretKeySpec(ByteArray(32),"HmacSHA256"))
        val prk=mac.doFinal(bytes)
        bytes.fill(0)
        mac.init(SecretKeySpec(prk,"HmacSHA256"))
        prk.fill(0)
        val derived=mac.doFinal(prefix.toByteArray()+byteArrayOf(1))
        val protection=KeyProtection.Builder(KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build()
        try { store().setEntry(alias,KeyStore.SecretKeyEntry(SecretKeySpec(derived,"AES")),protection) }
        finally { derived.fill(0) }
    }
    private fun key()=store().getKey(alias,null) as SecretKey
    private fun seal(doc:JSONObject,tag:String):String {
        val c=Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.ENCRYPT_MODE,key())
        c.updateAAD(tag.toByteArray())
        return tag+Base64.encodeToString(c.iv+c.doFinal(doc.toString().toByteArray()),flags)
    }
    private fun open(blob:String?,tag:String):JSONObject {
        if(blob==null) return JSONObject()
        require(blob.startsWith(tag))
        val bytes=Base64.decode(blob.substring(tag.length),flags)
        require(bytes.size>=28)
        val c=Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.DECRYPT_MODE,key(),GCMParameterSpec(128,bytes,0,12))
        c.updateAAD(tag.toByteArray())
        return JSONObject(String(c.doFinal(bytes,12,bytes.size-12),Charsets.UTF_8))
    }
    private fun prefs(ctx:Context)=ctx.getSharedPreferences("rime-account-v1",Context.MODE_PRIVATE)
    private const val local="rime-pending-v1."
    private const val applied="rime-applied-v1."
    @Synchronized fun remember(ctx:Context,entry:String) {
        val p=prefs(ctx)
        val pending=open(p.getString("pending",null),local)
        val seen=open(p.getString("applied",null),applied)
        val clock=seen.optJSONArray(entry)?.getJSONObject(1) ?: JSONObject()
        val value=JSONArray().put(true).put(clock).put(1)
        pending.put(entry,value)
        seen.put(entry,value)
        check(p.edit().putString("pending",seal(pending,local)).putString("applied",seal(seen,applied)).commit())
    }
    private fun sameClock(a:JSONObject,b:JSONObject)=a.length()==b.length() &&
        a.keys().asSequence().all { b.has(it) && a.getLong(it)==b.getLong(it) }

    fun exchange(ctx:Context, call:(String,JSONObject?)->JSONObject) {
        val p=prefs(ctx)
        val batch=synchronized(this) { open(p.getString("pending",null),local) }
        repeat(4) {
            val response=call("GET",null)
            val revision=response.getLong("revision")
            val doc=if(response.isNull("blob")) { require(revision==0L); JSONObject() }
                else open(response.getString("blob"),prefix)
            var dirty=false
            for(entry in batch.keys()) {
                val remote=doc.optJSONArray(entry)
                val value=batch.getJSONArray(entry)
                if(remote==null || (!remote.getBoolean(0) && sameClock(remote.getJSONObject(1),value.getJSONObject(1)))) {
                    doc.put(entry,value)
                    dirty=true
                }
            }
            require(doc.length()<=10000)
            if(dirty) {
                try { call("PUT",JSONObject().put("expectedRevision",revision).put("blob",seal(doc,prefix))) }
                catch(e:IOException) { if(e.message=="sync HTTP 409") return@repeat else throw e }
            }
            synchronized(this) {
                val pending=open(p.getString("pending",null),local)
                for(entry in batch.keys()) {
                    if(pending.optJSONArray(entry)?.toString()==batch.getJSONArray(entry).toString())pending.remove(entry)
                }
                check(p.edit().putString("pending",seal(pending,local))
                    .putString("incoming",seal(doc,"rime-incoming-v1.")).commit())
            }
            applyIncoming(ctx)
            return
        }
        throw IOException("Rime revision conflict")
    }
    private val imports=java.util.concurrent.Executors.newSingleThreadScheduledExecutor()
    private var retryQueued=false
    fun applyIncoming(ctx:Context) {
        imports.execute {
            try { applyWhenIdle(ctx) }
            catch(e:Exception) { android.util.Log.w("RimeAccount","Import deferred: ${e.javaClass.simpleName}") }
        }
    }
    fun pendingCount(ctx:Context):Int {
        val raw=prefs(ctx).getString("pending",null) ?: return 0
        return open(raw,local).length()
    }
    fun status(ctx:Context):String {
        val p=prefs(ctx)
        return if(p.contains("incoming")) "已下载，等待词库应用" else "同步完成"
    }
    fun afterImports(callback:()->Unit) {
        imports.execute { callback() }
    }
    private fun strength(value:JSONArray)=if(value.length()>=3) value.getInt(2).coerceIn(0,32) else if(value.getBoolean(0)) 1 else 0
    private fun applyWhenIdle(ctx:Context) {
        val p=prefs(ctx)
        val blob:String
        val incoming:JSONObject
        val seen:JSONObject
        val pending:JSONObject
        synchronized(this) {
            blob=p.getString("incoming",null) ?: return
            incoming=open(blob,"rime-incoming-v1.")
            seen=open(p.getString("applied",null),applied)
            pending=open(p.getString("pending",null),local)
        }
        var count=0
        var complete=true
        for(entry in incoming.keys()) {
            val next=incoming.getJSONArray(entry)
            val old=seen.optJSONArray(entry)
            if(old!=null && old.getBoolean(0)==next.getBoolean(0) &&
                sameClock(old.getJSONObject(1),next.getJSONObject(1)) &&
                strength(old)>=strength(next))continue
            if(pending.has(entry)) { complete=false; continue }
            val parts=entry.split('\t')
            require(parts.size==2 && parts[0].matches(Regex("[一-鿿㐀-䶿]{1,64}")) &&
                parts[1].matches(Regex("[a-z]{1,8}( [a-z]{1,8})*")) &&
                parts[1].split(' ').size==parts[0].length)
            if(count>=16) {
                applyIncoming(ctx)
                complete=false
                break
            }
            val accepted=co.heyin.trial.Main.worker.submit<Boolean> {
                co.heyin.trial.Main.prepare(ctx)
                co.heyin.trial.Main.applyLearned(parts[0],parts[1],next.getBoolean(0),strength(next))
            }.get()
            if(!accepted) {
                scheduleRetry(ctx)
                complete=false
                break
            }
            seen.put(entry,next)
            count++
        }
        synchronized(this) {
            val edit=p.edit()
            if(count>0)edit.putString("applied",seal(seen,applied))
            if(complete)edit.remove("incoming")
            check(edit.commit())
        }
    }
    private fun scheduleRetry(ctx:Context) {
        synchronized(this) {
            if(retryQueued) return
            retryQueued=true
        }
        imports.schedule({
            synchronized(this) { retryQueued=false }
            try { applyWhenIdle(ctx) }
            catch(e:Exception) { android.util.Log.w("RimeAccount","Import deferred: ${e.javaClass.simpleName}") }
        }, 2, java.util.concurrent.TimeUnit.SECONDS)
    }
}
