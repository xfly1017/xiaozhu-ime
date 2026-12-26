package co.heyin.xiaozhu

import android.app.Activity
import android.content.Intent
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Bundle
import android.provider.Settings
import android.view.Gravity
import android.view.inputmethod.InputMethodManager
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import co.heyin.xiaozhu.ime.ImeSync
import com.google.zxing.integration.android.IntentIntegrator

/** Standalone version of the original 1.1 IME management page. */
class ImeHomeActivity : Activity() {
    private val accent = Color.rgb(97, 184, 97)
    private val text = Color.rgb(35, 35, 35)
    private val muted = Color.rgb(102, 102, 102)
    private lateinit var status: TextView
    private lateinit var syncStatus: TextView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor = Color.rgb(248, 246, 247)
        window.navigationBarColor = Color.rgb(248, 246, 247)
        window.decorView.systemUiVisibility =
            android.view.View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR or android.view.View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR

        val content = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20), dp(22), dp(20), dp(32))
            setBackgroundColor(Color.rgb(248, 246, 247))
        }
        content.addView(label("专注输入法", 26f, text, bold = true))
        content.addView(label("简单输入，随手表达", 15f, muted).apply {
            setPadding(0, dp(3), 0, dp(12))
        })

        val hero = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(18), dp(18), dp(18))
            background = rounded(Color.rgb(235, 246, 232), 20)
        }
        hero.addView(label("开启输入法", 19f, Color.rgb(22, 101, 52), bold = true))
        status = label("正在读取状态…", 15f, text).apply {
            setPadding(0, dp(8), 0, dp(14))
        }
        hero.addView(status)
        hero.addView(actionButton("启用输入法", filled = false) {
            startActivity(Intent(Settings.ACTION_INPUT_METHOD_SETTINGS))
        })
        hero.addView(actionButton("切换到专注输入法", filled = true) {
            (getSystemService(INPUT_METHOD_SERVICE) as InputMethodManager).showInputMethodPicker()
        })
        content.addView(hero)

        content.addView(section("输入体验"))
        val trial = EditText(this).apply {
            hint = "在这里试试中文、英文和常用语"
            textSize = 16f
            minLines = 2
            maxLines = 5
            gravity = Gravity.TOP
            setSingleLine(false)
            setPadding(dp(16), dp(15), dp(16), dp(15))
            background = rounded(Color.WHITE, 18, Color.rgb(234, 236, 239))
        }
        content.addView(trial, LinearLayout.LayoutParams(-1, dp(116)))

        content.addView(section("设置"))
        val backup = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(16), dp(16), dp(16))
            background = rounded(Color.WHITE, 18, Color.rgb(234, 236, 239))
            isClickable = true
            isFocusable = true
            setOnClickListener { startActivity(Intent(this@ImeHomeActivity, ImeBackupActivity::class.java)) }
        }
        backup.addView(label("词库与备份  ›", 17f, text, bold = true))
        backup.addView(label("查看独立词库、导入旧输入法数据", 13f, muted).apply {
            setPadding(0, dp(5), 0, 0)
        })
        content.addView(backup)

        content.addView(section("文件快传"))
        content.addView(actionButton("查看本机文件与收发状态", filled = false) {
            startActivity(Intent(this@ImeHomeActivity, ImeTransferActivity::class.java))
        })

        content.addView(section("跨设备词库"))
        content.addView(actionButton("学习与跨设备词库管理", filled = false) {
            startActivity(Intent(this@ImeHomeActivity,MatureLearningActivity::class.java))
        })
        syncStatus = label("正在读取同步状态…", 14f, muted).apply {
            setPadding(dp(4), 0, 0, dp(8))
        }
        content.addView(syncStatus)
        content.addView(actionButton("扫码连接电脑", filled = true) {
            IntentIntegrator(this).apply {
                setDesiredBarcodeFormats(IntentIntegrator.QR_CODE)
                setPrompt("扫描电脑上专注输入法的配对码")
                setBeepEnabled(false)
            }.initiateScan()
        }.apply {
            setCompoundDrawablesWithIntrinsicBounds(android.R.drawable.ic_menu_camera, 0, 0, 0)
            compoundDrawablePadding = dp(8)
        })
        content.addView(actionButton("立即同步", filled = false) {
            syncStatus.text = "正在同步跨设备词库…"
            ImeSync.syncLearningNow(this) { ok ->
                syncStatus.text=if(ok) "跨设备词库同步完成" else "同步未完成，已保留本机数据，请重试"
            }
        })

        setContentView(ScrollView(this).apply {
            isFillViewport = true
            addView(content)
        })
        handlePairIntent(intent)
        co.heyin.xiaozhu.ime.ImeTransferService.start(this)
    }

    override fun onDestroy() {
        co.heyin.xiaozhu.ime.ImeTransferService.release(this)
        super.onDestroy()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        handlePairIntent(intent)
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        val result = IntentIntegrator.parseActivityResult(requestCode, resultCode, data)
        if (result == null) {
            super.onActivityResult(requestCode, resultCode, data)
            return
        }
        val contents = result.contents ?: return
        val pairing = ImeSync.pairingUriFromQr(contents)
        if (pairing == null) {
            syncStatus.text = "不是有效的专注输入法配对码"
            return
        }
        handlePairIntent(Intent(Intent.ACTION_VIEW, pairing))
    }

    private fun handlePairIntent(intent: Intent?) {
        val uri = intent?.data ?: return
        if (uri.scheme != "focusime") return
        syncStatus.text = "正在连接账号…"
        ImeSync.claim(this, uri) { result ->
            if (result != ImeSync.PairResult.FAILED)
                co.heyin.xiaozhu.ime.ImeTransferService.start(this)
            syncStatus.text = when (result) {
                ImeSync.PairResult.SYNCED -> if (ImeSync.hasKnowledgeKey())
                    "已连接，学习记录与知识词库已同步" else "已连接，学习记录已同步；词库需重新扫码"
                ImeSync.PairResult.PENDING_SYNC -> "已连接，同步待重试；请检查词库状态"
                ImeSync.PairResult.FAILED -> "连接失败或二维码已过期，请重新扫码"
            }
        }
    }

    override fun onResume() {
        super.onResume()
        val imeId = "$packageName/co.heyin.xiaozhu.ime.ZhuInputMethodService"
        val selected = Settings.Secure.getString(contentResolver, Settings.Secure.DEFAULT_INPUT_METHOD) == imeId
        val enabled = Settings.Secure.getString(contentResolver, Settings.Secure.ENABLED_INPUT_METHODS)
            ?.split(':')?.contains(imeId) == true
        status.text = when {
            selected -> "已选择专注输入法，可以在下方试写"
            enabled -> "已启用，点击下方按钮切换到专注输入法"
            else -> "在系统中启用并选择专注输入法"
        }
        syncStatus.text = ImeSync.knowledgeStatus(this) ?: if (ImeSync.hasAccount(this))
            if (ImeSync.hasKnowledgeKey()) "已连接同一个账号" else "学习记录已连接；词库需重新扫码"
            else "尚未连接；请扫描电脑上的配对码"
        ImeSync.schedule(this)
    }

    private fun section(title: String) = label(title, 18f, text, bold = true).apply {
        setPadding(0, dp(23), 0, dp(11))
    }

    private fun label(value: String, size: Float, color: Int, bold: Boolean = false) = TextView(this).apply {
        text = value
        textSize = size
        setTextColor(color)
        if (bold) setTypeface(null, Typeface.BOLD)
    }

    private fun actionButton(value: String, filled: Boolean, action: () -> Unit) = Button(this).apply {
        text = value
        isAllCaps = false
        textSize = 15f
        setTextColor(if (filled) Color.WHITE else Color.rgb(22, 101, 52))
        backgroundTintList = ColorStateList.valueOf(if (filled) accent else Color.WHITE)
        setOnClickListener { action() }
    }

    private fun rounded(fill: Int, radius: Int, stroke: Int? = null) = GradientDrawable().apply {
        setColor(fill)
        cornerRadius = dp(radius).toFloat()
        if (stroke != null) setStroke(dp(1), stroke)
    }

    private fun dp(value: Int): Int = (value * resources.displayMetrics.density + 0.5f).toInt()
}
