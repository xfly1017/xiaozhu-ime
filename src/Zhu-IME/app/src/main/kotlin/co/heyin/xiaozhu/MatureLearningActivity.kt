package co.heyin.xiaozhu

import android.app.Activity
import android.app.AlertDialog
import android.os.Bundle
import android.widget.*
import android.text.Editable
import android.text.TextWatcher
import co.heyin.xiaozhu.ime.ImeSync
import co.heyin.xiaozhu.ime.MatureInputCore
import java.util.concurrent.Executors
import java.text.DateFormat
import java.util.Date

/** Management only: keyboard layout and candidate ordering stay in the IME. */
class MatureLearningActivity : Activity() {
    private val worker=Executors.newSingleThreadExecutor()
    private lateinit var status: TextView
    private lateinit var list: LinearLayout
    private lateinit var query: EditText
    private var words=emptyList<Pair<String,String>>()
    private var bytes=0
    private var busy=false
    private val prefs by lazy { getSharedPreferences("ime_sync",MODE_PRIVATE) }
    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        val root=LinearLayout(this).apply { orientation=LinearLayout.VERTICAL;setPadding(28,36,28,24) }
        root.addView(TextView(this).apply { text="学习与跨设备词库";textSize=23f })
        root.addView(TextView(this).apply { text="管理新学习或同步的词语；旧学习暂不迁入。";textSize=14f })
        root.addView(CheckBox(this).apply {
            text="本机个性化学习";isChecked=prefs.getBoolean("matureLearningEnabled",true)
            setOnCheckedChangeListener { _,on -> prefs.edit().putBoolean("matureLearningEnabled",on).apply() }
        })
        root.addView(CheckBox(this).apply {
            text="跨设备词库同步";isChecked=prefs.getBoolean("matureSyncEnabled",true)
            setOnCheckedChangeListener { _,on -> prefs.edit().putBoolean("matureSyncEnabled",on).apply();refreshStatus() }
        })
        status=TextView(this).apply { textSize=17f;setPadding(0,16,0,16) };root.addView(status)
        root.addView(Button(this).apply {
            text="立即同步"
            setOnClickListener {
                if(busy)return@setOnClickListener
                busy=true;status.text="正在同步词库…";isEnabled=false
                ImeSync.syncLearningNow(this@MatureLearningActivity) { ok ->
                    busy=false;isEnabled=true
                    if(ok)load() else { status.text="同步未完成，已保留本机数据，请检查连接后重试" }
                }
            }
        })
        query=EditText(this).apply { hint="搜索共享词语";isSingleLine=true };root.addView(query)
        list=LinearLayout(this).apply { orientation=LinearLayout.VERTICAL };root.addView(list)
        query.addTextChangedListener(object:TextWatcher {
            override fun beforeTextChanged(s:CharSequence?,start:Int,count:Int,after:Int){}
            override fun onTextChanged(s:CharSequence?,start:Int,before:Int,count:Int){renderWords()}
            override fun afterTextChanged(s:Editable?){}
        })
        setContentView(ScrollView(this).apply { addView(root) });load()
    }
    private fun load() {
        status.text="正在读取本机词库…"
        worker.execute {
            val result=runCatching {
                val document=MatureInputCore.exportLearning(this)
                val rows=document.lineSequence().drop(1).mapNotNull { line ->
                    val f=line.split('\t')
                    if(f.size!=7 || f[0]!="W")null else {
                        val data=f[1].chunked(2).map { it.toInt(16).toByte() }.toByteArray()
                        String(data,Charsets.UTF_8) to f[2]
                    }
                }.distinct().toList()
                document.toByteArray(Charsets.UTF_8).size to rows
            }
            runOnUiThread {
                if(isFinishing||isDestroyed)return@runOnUiThread
                result.onSuccess { bytes=it.first;words=it.second;refreshStatus();renderWords() }
                    .onFailure { status.text="读取失败，原有数据已保留" }
            }
        }
    }
    private fun refreshStatus() {
        if(!::status.isInitialized)return
        val last=prefs.getLong("matureLastSuccess",0)
        val sync=when {
            !prefs.getBoolean("matureSyncEnabled",true)->"跨设备同步已关闭"
            !ImeSync.hasAccount(this)->"尚未连接账号，请返回扫码连接电脑"
            prefs.contains("matureError")->"上次同步未完成，可重试"
            last==0L->"尚未完成首次同步"
            else->"最近同步："+DateFormat.getDateTimeInstance().format(Date(last))
        }
        status.text="共享词库 ${words.size} 个词，占用 ${bytes/1024+1} KB\n$sync"
    }
    private fun renderWords() {
        if(!::list.isInitialized)return
        list.removeAllViews()
        val matches=words.filter { it.first.contains(query.text.toString()) || it.second.contains(query.text.toString()) }
        if(matches.isEmpty())list.addView(TextView(this).apply { text="暂无匹配词语；成功上屏后会自动学习" })
        for((word,reading) in matches.take(100))list.addView(Button(this).apply {
            isAllCaps=false
            text="$word  ${reading.replace('\'',' ')}"
            setOnClickListener {
                AlertDialog.Builder(this@MatureLearningActivity).setTitle("删除这个学习词？")
                    .setMessage("删除会随词库同步到其他设备；基础词典中的词仍可能出现。")
                    .setNegativeButton("取消",null).setPositiveButton("删除") { _,_ ->
                        status.text="正在删除…"
                        worker.execute {
                            val ok=runCatching { MatureInputCore.forgetLearning(this@MatureLearningActivity,word,reading) }.isSuccess
                            runOnUiThread { if(ok){ImeSync.schedule(this@MatureLearningActivity);load()}else status.text="删除未完成，请重试" }
                        }
                    }.show()
            }
        })
        if(matches.size>100)list.addView(TextView(this).apply { text="匹配较多，请输入更多文字缩小范围" })
    }
    override fun onDestroy(){worker.shutdown();super.onDestroy()}
}
