package co.heyin.xiaozhu.ime

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.widget.*
import com.google.zxing.integration.android.IntentIntegrator

class RimePairActivity : Activity() {
    private lateinit var status: TextView
    private lateinit var auto: Switch
    private lateinit var action: Button
    override fun onCreate(saved: Bundle?) {
        super.onCreate(saved)
        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            val pad = (24 * resources.displayMetrics.density).toInt()
            setPadding(pad,pad,pad,pad)
        }
        layout.addView(TextView(this).apply { text="个人词库同步"; textSize=24f })
        layout.addView(TextView(this).apply {
            text="约每 30 分钟在后台同步一次。新词先记在本机，联网后自动补上。配对前的手机记录保留在本机。"
            textSize=16f
        })
        status=TextView(this)
        auto=Switch(this).apply { text="自动同步" }
        action=Button(this)
        layout.addView(status)
        layout.addView(auto)
        layout.addView(action)
        setContentView(layout)
        ready(if (ImeSync.hasAccount(this)) "已配对" else "尚未配对")
    }
    private fun ready(message:String) {
        val paired=ImeSync.hasAccount(this)
        val prefs=getSharedPreferences("ime_sync", MODE_PRIVATE)
        val last=prefs.getLong("rimeCheckedAt", 0L)
        val attempt=prefs.getLong("rimeAttemptAt", 0L)
        val enabled=prefs.getBoolean("rimeSyncEnabled", true)
        fun clock(value:Long)=if(value==0L) "无" else android.text.format.DateFormat.format("M月d日 HH:mm", value)
        val waiting=if(paired) RimeAccount.pendingCount(this) else 0
        auto.setOnCheckedChangeListener(null)
        auto.isChecked=paired && enabled
        auto.isEnabled=paired
        auto.setOnCheckedChangeListener { _, checked ->
            prefs.edit().putBoolean("rimeSyncEnabled", checked).commit()
            if (checked) ImeSync.ensureScheduled(this) else ImeSync.cancelScheduled(this)
            ready(if (checked) "已恢复自动同步" else "已关闭自动同步")
        }
        status.text=buildString {
            append(if(!paired) "未配对" else if(enabled) "自动同步已开启" else "自动同步已关闭")
            append("\n最近成功同步    ")
            append(clock(last))
            append("\n最近尝试    ")
            append(clock(attempt))
            append("\n待同步词条    ")
            append(waiting)
            append(" 条\n")
            append(message)
        }
        action.isEnabled=true
        action.text=if(paired) "立即同步" else "扫码配对"
        action.setOnClickListener {
            if(paired) {
                action.isEnabled=false
                status.text="正在同步…"
                ImeSync.syncLearningNow(this) { ok ->
                    RimeAccount.afterImports {
                        runOnUiThread { ready(if(ok) RimeAccount.status(this) else "同步未完成，请稍后重试") }
                    }
                }
            } else {
                IntentIntegrator(this).setDesiredBarcodeFormats(IntentIntegrator.QR_CODE)
                    .setPrompt("扫描电脑上的小住配对码").setBeepEnabled(false).initiateScan()
            }
        }
    }
    override fun onActivityResult(request:Int,result:Int,data:Intent?) {
        super.onActivityResult(request,result,data)
        val value=IntentIntegrator.parseActivityResult(request,result,data)?.contents ?: return
        val uri=ImeSync.pairingUriFromQr(value)
        if(uri?.getQueryParameter("key")==null) return ready("请使用带加密密钥的新配对码")
        action.isEnabled=false
        status.text="正在配对…"
        ImeSync.claim(this,uri) {
            ready(when(it) {
                ImeSync.PairResult.SYNCED -> "配对成功，已同步"
                ImeSync.PairResult.PENDING_SYNC -> "已配对，等待同步"
                else -> "配对失败，请检查二维码是否过期"
            })
        }
    }
}
