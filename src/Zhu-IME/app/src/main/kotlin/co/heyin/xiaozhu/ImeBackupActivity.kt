package co.heyin.xiaozhu

import android.app.Activity
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.util.TypedValue
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Switch
import android.widget.TextView
import co.heyin.xiaozhu.ime.ImeBackup
import java.nio.charset.StandardCharsets

/** File-based import/export for compatible IME backups. */
class ImeBackupActivity : Activity() {
    private val importRequest = 801
    private val exportRequest = 802
    private lateinit var status: TextView
    private lateinit var packList: LinearLayout
    private var pending: ImeBackup.Preview? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val pad = dp(20)
        status = TextView(this).apply {
            setTextColor(0xFF151716.toInt())
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            setPadding(0, dp(12), 0, dp(12))
        }
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad, pad, pad)
            setBackgroundColor(0xFFE2E3E8.toInt())
            addView(TextView(this@ImeBackupActivity).apply {
                text = "词库与备份"
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 22f)
                setTextColor(0xFF151716.toInt())
            })
            addView(TextView(this@ImeBackupActivity).apply {
                text = "可以导入 zhu-ime-complete-backup JSON。已学习的输入习惯会作为基础输入能力持续使用；导入的知识词库可在下方单独启用或停用。"
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
                setTextColor(0xFF333333.toInt())
                setPadding(0, dp(12), 0, dp(12))
            })
            addView(button("选择备份文件") { pickImport() })
            addView(button("确认导入") { applyImport() })
            addView(button("导出当前备份") { pickExport() })
            addView(status)
            addView(TextView(this@ImeBackupActivity).apply {
                text = "独立词库"
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 20f)
                setPadding(0, dp(12), 0, dp(8))
            })
            packList = LinearLayout(this@ImeBackupActivity).apply { orientation = LinearLayout.VERTICAL }
            addView(packList)
        }
        setContentView(ScrollView(this).apply { addView(column) })
        refreshStatus("尚未选择文件。")
        val opened = intent?.data
        if (opened != null) loadUri(opened)
    }

    private fun pickImport() {
        startActivityForResult(
            Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                addCategory(Intent.CATEGORY_OPENABLE)
                type = "application/json"
                putExtra(Intent.EXTRA_MIME_TYPES, arrayOf("application/json", "text/plain", "application/octet-stream"))
            },
            importRequest,
        )
    }

    private fun pickExport() {
        startActivityForResult(
            Intent(Intent.ACTION_CREATE_DOCUMENT).apply {
                addCategory(Intent.CATEGORY_OPENABLE)
                type = "application/json"
                putExtra(Intent.EXTRA_TITLE, "zhu-ime-complete-backup.json")
            },
            exportRequest,
        )
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        if (requestCode == importRequest) loadUri(uri)
        if (requestCode == exportRequest) writeExport(uri)
    }

    private fun loadUri(uri: Uri) {
        try {
            val text = contentResolver.openInputStream(uri)?.use { it.readBytes().toString(StandardCharsets.UTF_8) }
                ?: throw IllegalStateException("无法读取文件")
            pending = ImeBackup.preview(text)
            val preview = pending!!
            refreshStatus("备份可导入：含基础输入学习数据、独立词库 ${preview.packs} 份、短语 ${preview.phrases} 条。点“确认导入”继续。")
        } catch (error: Exception) {
            pending = null
            refreshStatus("无法预览：${error.message}")
        }
    }

    private fun applyImport() {
        val preview = pending
        if (preview == null) {
            refreshStatus("请先选择备份文件。")
            return
        }
        try {
            ImeBackup.apply(this, preview)
            refreshStatus("已导入。基础输入学习数据已生效，独立词库见下方。")
        } catch (error: Exception) {
            refreshStatus("导入失败：${error.message}")
        }
    }

    private fun writeExport(uri: Uri) {
        try {
            val json = ImeBackup.export(this).toString(2)
            contentResolver.openOutputStream(uri)?.use { it.write(json.toByteArray(StandardCharsets.UTF_8)) }
                ?: throw IllegalStateException("无法写入文件")
            refreshStatus("已导出专注输入法备份。")
        } catch (error: Exception) {
            refreshStatus("导出失败：${error.message}")
        }
    }

    private fun refreshStatus(message: String) {
        val current = ImeBackup.status(this)
        status.text = "$message\n基础词库：包含已学习的输入习惯。独立词库 ${current.packs} 份，短语 ${current.phrases} 条。"
        packList.removeAllViews()
        val packs = ImeBackup.knowledgePackStates(this)
        if (packs.isEmpty()) {
            packList.addView(TextView(this).apply { text = "暂无独立词库。"; textSize = 16f })
        }
        for (pack in packs) {
            packList.addView(Switch(this).apply {
                text = pack.name
                textSize = 16f
                isChecked = pack.enabled
                setOnCheckedChangeListener { _, enabled ->
                    try {
                        ImeBackup.setKnowledgePackEnabled(this@ImeBackupActivity, pack.id, enabled)
                        refreshStatus("${pack.name}已${if (enabled) "启用" else "停用"}，下次打开键盘生效。")
                    } catch (error: Exception) {
                        refreshStatus("词库状态修改失败：${error.message}")
                    }
                }
            }
            )
        }
    }

    private fun button(label: String, onClick: () -> Unit): Button {
        return Button(this).apply {
            text = label
            setOnClickListener { onClick() }
        }
    }

    private fun dp(value: Int): Int {
        return TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_DIP,
            value.toFloat(),
            resources.displayMetrics,
        ).toInt()
    }
}
