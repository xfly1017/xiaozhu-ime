package co.heyin.xiaozhu

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.view.Gravity
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.ArrayAdapter
import android.widget.TextView
import co.heyin.xiaozhu.ime.ImeSync
import co.heyin.xiaozhu.ime.ImeTransferKey
import co.heyin.xiaozhu.ime.ImeTransferProtocol
import co.heyin.xiaozhu.ime.ImeTransferService
import java.io.File
import java.util.concurrent.Executors

/** Local files and account-paired LAN transfers. */
class ImeTransferActivity : Activity() {
    private val worker = Executors.newCachedThreadPool()
    private lateinit var status: TextView
    private lateinit var list: LinearLayout
    private lateinit var host: EditText
    private lateinit var target: Spinner
    private lateinit var online: Spinner
    @Volatile private var confirmReceive = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 32, 24, 24)
        }
        root.addView(TextView(this).apply { text = "文件快传"; textSize = 24f })
        status = TextView(this).apply {
            text = if (ImeSync.hasAccount(this@ImeTransferActivity) && ImeTransferKey.hasKey())
                "已关联，接收服务正在启动" else "请先在管理页重新扫码关联设备"
            textSize = 14f
        }
        root.addView(status)
        root.addView(Button(this).apply {
            text = "选择本机文件"
            setOnClickListener {
                startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                    type = "*/*"
                    addCategory(Intent.CATEGORY_OPENABLE)
                }, PICK_FILE)
            }
        })
        host = EditText(this).apply {
            hint = "目标设备的局域网 IPv4 地址"
            inputType = android.text.InputType.TYPE_CLASS_PHONE
            setSingleLine(true)
        }
        root.addView(host)
        online = Spinner(this).apply {
            adapter = ArrayAdapter(this@ImeTransferActivity,
                android.R.layout.simple_spinner_dropdown_item,
                listOf("手动输入地址"))
        }
        root.addView(online)
        target = Spinner(this).apply {
            adapter = ArrayAdapter(this@ImeTransferActivity,
                android.R.layout.simple_spinner_dropdown_item,
                listOf("小注同学", "手机输入法", "电脑输入法"))
        }
        root.addView(target)
        val preferences = getSharedPreferences("ime_transfer", MODE_PRIVATE)
        confirmReceive = preferences.getBoolean("confirmReceive", false)
        root.addView(CheckBox(this).apply {
            text = "接收文件前逐次确认"
            isChecked = confirmReceive
            setOnCheckedChangeListener { _, checked ->
                confirmReceive = checked
                preferences.edit().putBoolean("confirmReceive", checked).apply()
            }
        })
        list = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        root.addView(ScrollView(this).apply { addView(list) },
            LinearLayout.LayoutParams(-1, 0, 1f))
        setContentView(root)
        refresh()
        ImeTransferService.start(this)
        updateServiceState()
    }

    private fun refresh() {
        list.removeAllViews()
        val files = ImeTransferProtocol.files(this)
        if (files.isEmpty()) {
            list.addView(TextView(this).apply {
                text = "本机还没有快传文件"
                gravity = Gravity.CENTER
            }, LinearLayout.LayoutParams(-1, 180))
        }
        files.forEach { file ->
            val row = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL }
            row.addView(TextView(this).apply {
                text = "${file.name}\n${file.length()} 字节"
                textSize = 15f
            }, LinearLayout.LayoutParams(0, -2, 1f))
            row.addView(Button(this).apply {
                text = "发送"
                setOnClickListener { send(file) }
            })
            list.addView(row)
        }
    }

    private fun send(file: File) {
        val peer = ImeTransferService.onlinePeers.getOrNull(online.selectedItemPosition - 1)
        val address = peer?.host ?: host.text.toString().trim()
        val port = peer?.port ?: when (target.selectedItemPosition) {
            0 -> 18765
            1 -> 18766
            else -> 18767
        }
        if (address.isEmpty()) {
            status.text = "请填写目标设备的局域网地址"
            return
        }
        status.text = "正在发送 ${file.name}…"
        worker.execute {
            val result = runCatching { ImeTransferProtocol.send(this, address, port, file) }
            runOnUiThread {
                status.text = result.fold(
                    onSuccess = { "已发送 ${file.name}，接收端已校验" },
                    onFailure = { "发送失败：${it.message ?: it.javaClass.simpleName}" })
            }
        }
    }

    private fun updateServiceState() {
        val selected = online.selectedItem?.toString()
        val labels = listOf("手动输入地址") + ImeTransferService.onlinePeers.map {
            "${it.kind} · ${it.host}"
        }
        if (online.adapter.count != labels.size ||
            (1 until labels.size).any { online.adapter.getItem(it) != labels[it] }) {
            online.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, labels)
            val position = labels.indexOf(selected)
            if (position >= 0) online.setSelection(position)
        }
        val saved = getSharedPreferences("ime_transfer", MODE_PRIVATE).getString("status", null)
        if (saved != null && !status.text.startsWith("正在发送") && !status.text.startsWith("已发送")) {
            if (status.text != saved) { status.text = saved; refresh() }
        }
        status.postDelayed({ if (!isFinishing && !isDestroyed) updateServiceState() }, 1000)
    }

    @Deprecated("Legacy result API")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != PICK_FILE || resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        status.text = "正在加入本机文件…"
        worker.execute {
            val result = runCatching { ImeTransferProtocol.importFile(this, uri) }
            runOnUiThread {
                status.text = result.fold(
                    onSuccess = { "已加入 ${it.name}" },
                    onFailure = { "添加失败：${it.message ?: it.javaClass.simpleName}" })
                refresh()
            }
        }
    }

    override fun onDestroy() {
        ImeTransferService.release(this)
        worker.shutdownNow()
        super.onDestroy()
    }

    companion object { private const val PICK_FILE = 21 }
}
