package co.heyin.xiaozhu.ime

import android.content.Context
import android.inputmethodservice.InputMethodService
import android.util.Log
import android.view.View
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputMethodManager
import android.widget.LinearLayout
import android.widget.TextView
import co.heyin.xiaozhu.ImeModuleFlag

/** System-visible entry point. The keyboard implementation is delivered by ime_feature. */
class ZhuInputMethodService : InputMethodService() {
    private var session: ZhuImeSession? = null
    private var clipboardSync: ImeClipboardSync? = null

    override fun onCreate() {
        super.onCreate()
        session = loadSession()
        clipboardSync = ImeClipboardSync.acquire(this)
        ImeTransferService.start(this)
    }

    override fun onCreateInputView(): View {
        if (session == null) session = loadSession()
        return session?.onCreateInputView() ?: unavailableView()
    }

    override fun onStartInputView(info: EditorInfo?, restarting: Boolean) {
        super.onStartInputView(info, restarting)
        val enabled = ImeModuleFlag.read(this)
        if (!enabled && session != null) {
            session?.onDestroy()
            session = null
            setInputView(unavailableView())
        } else if (enabled && session == null) {
            session = loadSession()
            setInputView(session?.onCreateInputView() ?: unavailableView())
        }
        session?.onStartInputView(info, restarting)
    }

    override fun onFinishInputView(finishingInput: Boolean) {
        session?.onFinishInputView(finishingInput)
        super.onFinishInputView(finishingInput)
    }

    override fun onDestroy() {
        ImeTransferService.release(this)
        if (clipboardSync != null) ImeClipboardSync.release()
        clipboardSync = null
        session?.onDestroy()
        session = null
        super.onDestroy()
    }

    override fun onEvaluateFullscreenMode(): Boolean = false
    override fun onUpdateSelection(oldSelStart: Int, oldSelEnd: Int, newSelStart: Int, newSelEnd: Int, candidatesStart: Int, candidatesEnd: Int) {
        super.onUpdateSelection(oldSelStart, oldSelEnd, newSelStart, newSelEnd, candidatesStart, candidatesEnd)
        if (newSelStart == newSelEnd) session?.onSelectionChanged(newSelStart, candidatesStart, candidatesEnd)
    }

    private fun loadSession(): ZhuImeSession? {
        val enabled = ImeModuleFlag.read(this)
        if (!enabled) return null
        return runCatching {
            val clazz = classLoader.loadClass("co.heyin.xiaozhu.ime.ZhuImeSessionImpl")
            clazz.getConstructor(InputMethodService::class.java).newInstance(this) as ZhuImeSession
        }.onFailure { Log.e("ZhuImeProxy", "Failed to load IME module", it) }.getOrNull()
    }

    private fun unavailableView(): View = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL
        val message = TextView(this@ZhuInputMethodService).apply {
            text = "专注输入法暂时无法启动，请重新打开应用检查。"
            textSize = 16f
            setPadding(24, 24, 24, 16)
        }
        addView(message)
        addView(TextView(this@ZhuInputMethodService).apply {
            text = "切换输入法"
            textSize = 16f
            setPadding(24, 16, 24, 24)
            setOnClickListener {
                (getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager)
                    .showInputMethodPicker()
            }
        })
    }
}
