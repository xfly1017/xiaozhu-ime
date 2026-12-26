package co.heyin.xiaozhu.ime

import android.view.View
import android.view.inputmethod.EditorInfo

interface ZhuImeSession {
    fun onSelectionChanged(selection: Int, composingStart: Int, composingEnd: Int) {}
    fun onCreateInputView(): View
    fun onStartInputView(info: EditorInfo?, restarting: Boolean)
    fun onFinishInputView(finishingInput: Boolean)
    fun onDestroy()
}
