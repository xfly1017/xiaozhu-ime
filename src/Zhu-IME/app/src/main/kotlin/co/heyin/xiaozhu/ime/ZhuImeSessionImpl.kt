package co.heyin.xiaozhu.ime

import android.Manifest
import android.content.ClipDescription
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import android.view.View
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import android.view.inputmethod.InputContentInfo
import android.view.inputmethod.InputMethodManager
import android.inputmethodservice.InputMethodService
import android.content.pm.PackageManager
import android.widget.Toast
import co.heyin.xiaozhu.ImeBackupActivity
import com.doubao.ime.app.AdaptivePhraseLearning
import com.doubao.ime.app.T9Candidates
import com.doubao.ime.app.KnowledgeParser
import com.doubao.ime.app.ZhuFavoritesClient
import org.json.JSONArray
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.Executors
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit

internal object CandidateText {
    fun merge(prefix: String, committed: String): String {
        if (prefix.isNotEmpty() && committed.length > prefix.length && committed.startsWith(prefix)) {
            return committed
        }
        return prefix + committed
    }
}

/**
 * Own InputMethodService with an offline AOSP dictionary candidate path.
 */
class ZhuImeSessionImpl(private val host: InputMethodService) : ZhuImeSession {
    private var dictionary: PinyinDictionary? = null
    @Volatile private var sharedInputCore: SharedInputCore? = null
    @Volatile private var matureCore: MatureInputCore? = null
    private var selectedReading = ""
    @Volatile private var matureEpoch = 0L
    private data class PendingMatureCommit(val text:String,val reading:String,val connection:InputConnection,val epoch:Long,
        var ended:Boolean=false,var matched:Boolean=false)
    private var pendingMatureCommit: PendingMatureCommit? = null
    private var afterMatureCommit: (() -> Unit)? = null
    @Volatile private var knowledgeLibrary: KnowledgeLibrary? = null
    private lateinit var keyboard: ZhuKeyboardView
    private lateinit var clipboard: ClipboardManager
    private var layout = ImeLayout.Chinese
    private var textLayout = ImeLayout.Chinese
    private var shiftState = ShiftState.Off
    private val composition = StringBuilder()
    private var arithmeticInput = false
    private var spellingCursor = Int.MAX_VALUE
    override fun onSelectionChanged(selection: Int, composingStart: Int, composingEnd: Int) {
        pendingMatureCommit?.let { pending ->
            if (pending.epoch == matureEpoch && pending.connection === host.currentInputConnection && composingStart < 0 && composingEnd < 0) {
                pending.ended = true
                if (pending.matched) finishMatureCommit(pending)
            }
        }
        if (composition.isEmpty() || composition.any { it !in 'a'..'z' } || selectedPrefix.isNotEmpty()) return
        if (composingStart >= 0 && selection in composingStart..composingEnd) {
            val offset = (selection - composingStart).coerceIn(0, displayedPreedit.length)
            spellingCursor = displayedPreedit.take(offset).count { it in 'a'..'z' }.coerceAtMost(composition.length)
        }
    }
    private var correctionLearningEnabled = false
    private var inputViewActive = false
    private var confirmedTail = false
    private var confirmedT9Options: List<Pair<String, String>> = emptyList()
    private val selectedPrefix = StringBuilder()
    private val typedDigits = StringBuilder()
    private var selectedSegmentReplacement: String? = null
    private data class SelectionSnapshot(
        val composition: String,
        val prefix: String,
        val confirmedTail: Boolean,
        val options: List<Pair<String, String>>,
        val digits: String,
        val selectedSegment: String?,
        val reading: String,
    )
    private val selectionHistory = ArrayDeque<SelectionSnapshot>()
    private var candidates: List<String> = emptyList()
    private var candidateMatches: List<PinyinDictionary.Candidate> = emptyList()
    private var candidatesPending = false
    private var displayedPreedit = ""
    private var displayedSegments: List<Pair<String, String>> = emptyList()
    private var displayedRaw = ""
    private data class ColdPreview(
        val preedits: Map<String, String> = emptyMap(),
        val candidates: Map<String, List<String>> = emptyMap(),
        val letterCandidates: Map<String, List<String>> = emptyMap(),
    )
    @Volatile private var coldPreview = ColdPreview(preedits = runCatching {
        host.assets.open("ime/t9_preview.tsv").bufferedReader().useLines { lines ->
            lines.mapNotNull { line ->
                val parts = line.split('\t', limit = 2)
                if (parts.size == 2) parts[0] to parts[1] else null
            }.toMap()
        }
    }.onFailure { Log.e("ZhuImePerf", "T9 preview load failed", it) }.getOrDefault(emptyMap()))
    private val candidateWorker = ThreadPoolExecutor(1, 1, 0, TimeUnit.MILLISECONDS, LinkedBlockingQueue())
    private val knowledgeWorker = Executors.newSingleThreadExecutor()
    private val dictionaryWorker = Executors.newSingleThreadExecutor()
    private val coreWorker = Executors.newSingleThreadExecutor()
    private var pendingCandidateTask: Runnable? = null
    @Volatile private var candidateRevision = 0L
    @Volatile private var destroyed = false
    private var learnedPreferred: String? = null
    private var knowledgeEntries: Map<String, KnowledgeParser.Entry> = emptyMap()
    private var symbolCategory = 7
    private val recentSymbols = ArrayList<String>().apply {
        val saved = host.getSharedPreferences("ime_symbols", Context.MODE_PRIVATE)
            .getString("recent", "[]") ?: "[]"
        val array = runCatching { JSONArray(saved) }.getOrElse { JSONArray() }
        for (index in 0 until minOf(array.length(), 28)) {
            val symbol = array.optString(index)
            if (symbol.isNotEmpty() && symbol !in this) add(symbol)
        }
    }
    private var enterLabel = "换行"
    private var favoriteCategory = ""
    private var clipboardHint: String? = null
    private var voiceClient: ImeStreamingAsrClient? = null
    private var voiceRequest = 0
    private var voiceHolding = false
    private var voiceFinal = false
    private var voiceText = ""
    private var voiceConnection: InputConnection? = null
    private var voiceComposing = false
    private val voiceTimeout = Runnable {
        if (!voiceFinal && !voiceHolding) {
            cancelVoice()
            Toast.makeText(host, "识别超时，请重新长按", Toast.LENGTH_SHORT).show()
        }
    }
    private val hintHandler = Handler(Looper.getMainLooper())
    private val clearClipboardHint = Runnable {
        clipboardHint = null
        if (::keyboard.isInitialized) keyboard.setClipboardHint(null)
    }
    private val clipHistory = ArrayList<String>()
    private val clipListener = ClipboardManager.OnPrimaryClipChangedListener { captureClipboard() }

    init {
        coreWorker.execute {
            val mature = runCatching { MatureInputCore.load(host) }
                .onFailure { Log.e("ZhuImePerf", "mature core load failed", it) }.getOrNull()
            hintHandler.post {
                if (destroyed) mature?.close() else {
                    matureCore = mature
                    if (mature == null) Toast.makeText(host,"拼音内核加载失败，请重开输入法",Toast.LENGTH_LONG).show()
                    if (mature != null && composition.isNotEmpty()) { refreshCandidates(); render() }
                }
            }
            val coreStarted = SystemClock.elapsedRealtimeNanos()
            val core = runCatching {
                val primary = host.assets.open("ime/aosp_pinyin.dict.yaml").use { it.readBytes() }
                val supplement = host.assets.open("ime/general_pinyin.dict.yaml").use { it.readBytes() }
                val shared = host.assets.open("ime/shared_pinyin.dict.yaml").use { it.readBytes() }
                SharedInputCore.load(primary, supplement, shared)?.also { inputCore ->
                    inputCore.configureCorrections(java.io.File(host.filesDir, "corrections-v1.tsv"))
                    inputCore.configureFeedback(java.io.File(host.filesDir, "candidate-feedback-v1.tsv"))
                    val wordModelLoaded = runCatching {
                        host.assets.open("ime/word-model.bin").use { inputCore.loadContextModel(it.readBytes()) }
                    }.getOrDefault(false)
                    if (!wordModelLoaded) runCatching {
                        host.assets.open("ime/context-trigrams.tsv").use { inputCore.loadContextModel(it.readBytes()) }
                    }
                    inputCore.importLocalLearning(ImeSync.localSnapshot(host))
                    inputCore.importAccountLearning(ImeSync.accountLearning(host))
                    knowledgeLibrary?.let { library ->
                        inputCore.setKnowledge(library.coreEntries())
                    }
                    inputCore.candidates("9", 1)
                    inputCore.preedit("9")
                    inputCore.segments("9")
                }
            }.onFailure { Log.e("ZhuImePerf", "shared core load failed", it) }.getOrNull()
            hintHandler.post {
                if (destroyed) core?.close() else {
                    sharedInputCore = core
                    Log.i("ZhuImePerf", "sharedCoreReady=${core != null} " +
                        "sharedCoreLoadMs=${(SystemClock.elapsedRealtimeNanos() - coreStarted) / 1_000_000}")
                    if (core != null && composition.isNotEmpty()) {
                        refreshCandidates()
                        render()
                    }
                }
            }
        }
        candidateWorker.execute {
            val preview = runCatching {
                val candidates = host.assets.open("ime/t9_candidate_preview.tsv").bufferedReader().useLines { lines ->
                    lines.mapNotNull { line ->
                        val parts = line.split('\t', limit = 2)
                        if (parts.size == 2) parts[0] to parts[1].split(' ') else null
                    }.toMap()
                }
                val letterCandidates = host.assets.open("ime/pinyin_candidate_preview.tsv").bufferedReader().useLines { lines ->
                    lines.mapNotNull { line ->
                        val parts = line.split('\t', limit = 2)
                        if (parts.size == 2) parts[0] to parts[1].split(' ') else null
                    }.toMap()
                }
                ColdPreview(coldPreview.preedits, candidates, letterCandidates)
            }.onFailure { Log.e("ZhuImePerf", "preview load failed", it) }
                .getOrDefault(ColdPreview(preedits = coldPreview.preedits))
            coldPreview = preview
            hintHandler.post {
                if (!destroyed && composition.isNotEmpty()) {
                    refreshCandidates()
                    render()
                }
            }
            dictionaryWorker.execute {
            val started = SystemClock.elapsedRealtimeNanos()
            val loaded = runCatching {
                host.assets.open("ime/aosp_pinyin.dict.yaml").use { primary ->
                    host.assets.open("ime/general_pinyin.dict.yaml").use { supplement ->
                        host.assets.open("ime/shared_pinyin.dict.yaml").use { shared ->
                            PinyinDictionary.load(primary, supplement, shared).also { it.prepareForInput() }
                        }
                    }
                }
            }.onFailure { Log.e("ZhuImePerf", "dictionary load failed", it) }.getOrNull()
            val loadMillis = (SystemClock.elapsedRealtimeNanos() - started) / 1_000_000
            Log.i("ZhuImePerf", "dictionaryLoadMs=$loadMillis")
            if (loaded != null) {
                hintHandler.post {
                    if (destroyed) return@post
                    dictionary = loaded
                    if (composition.isNotEmpty()) refreshCandidates()
                    render()
                }
                if (!destroyed) knowledgeWorker.execute {
                    val library = KnowledgeLibrary(host, loaded)
                    val changed = library.reload()
                    sharedInputCore?.setKnowledge(library.coreEntries())
                    hintHandler.post {
                        if (destroyed) return@post
                        knowledgeLibrary = library
                        if (changed && composition.isNotEmpty()) refreshCandidates()
                    }
                }
            }
            if (loaded != null && !destroyed) ImeSync.schedule(host)
            }
        }
        clipboard = host.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        clipboard.addPrimaryClipChangedListener(clipListener)
        loadClipHistory()
    }

    override fun onDestroy() {
        destroyed = true
        inputViewActive = false
        candidateUpdateGate.reset()
        cancelVoice()
        clipboard.removePrimaryClipChangedListener(clipListener)
        hintHandler.removeCallbacks(clearClipboardHint)
        AdaptivePhraseLearning.finishInput(host)
        candidateRevision++
        discardPendingCandidates()
        candidateWorker.shutdownNow()
        dictionaryWorker.shutdownNow()
        knowledgeWorker.shutdownNow()
        coreWorker.shutdownNow()
        sharedInputCore?.close()
        sharedInputCore = null
        matureCore?.close()
        matureCore = null
    }

    override fun onCreateInputView(): View {
        keyboard = ZhuKeyboardView(host)
        keyboard.listener = ZhuKeyboardView.Listener { action -> handle(action) }
        render()
        return keyboard
    }

    override fun onStartInputView(info: EditorInfo?, restarting: Boolean) {
        matureEpoch++
        pendingMatureCommit = null
        afterMatureCommit = null
        inputViewActive = true
        candidateRevision++
        discardPendingCandidates()
        candidateUpdateGate.reset()
        cancelVoice()
        sharedInputCore?.resetCorrection()
        val inputType = info?.inputType ?: 0
        val variation = inputType and android.text.InputType.TYPE_MASK_VARIATION
        val inputClass = inputType and android.text.InputType.TYPE_MASK_CLASS
        correctionLearningEnabled = info != null && inputType != 0 &&
            (info.imeOptions and EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING) == 0 &&
            !(inputClass == android.text.InputType.TYPE_CLASS_TEXT && variation in setOf(
                android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD,
                android.text.InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD,
                android.text.InputType.TYPE_TEXT_VARIATION_WEB_PASSWORD)) &&
            !(inputClass == android.text.InputType.TYPE_CLASS_NUMBER &&
                variation == android.text.InputType.TYPE_NUMBER_VARIATION_PASSWORD)
        if (!correctionLearningEnabled) AdaptivePhraseLearning.cancel()
        enterLabel = enterLabelFor(info)
        val library = knowledgeLibrary
        if (library != null) knowledgeWorker.execute {
            val changed = library.reload()
            if (changed) sharedInputCore?.setKnowledge(library.coreEntries())
            hintHandler.post {
                if (destroyed) return@post
                if (changed && library === knowledgeLibrary && composition.isNotEmpty()) refreshCandidates()
            }
        }
        hintHandler.removeCallbacks(clearClipboardHint)
        clipboardHint = null
        keyboard.setClipboardHint(null)
        keyboard.hidePanel()
        if (!restarting) {
            layout = when (inputClass) {
                android.text.InputType.TYPE_CLASS_NUMBER, android.text.InputType.TYPE_CLASS_PHONE -> ImeLayout.Number
                else -> textLayout
            }
            selectedReading = ""
            composition.clear()
            confirmedT9Options = emptyList()
            selectedSegmentReplacement = null
            selectionHistory.clear()
            confirmedTail = false
            selectedPrefix.clear()
            typedDigits.clear()
            candidates = emptyList()
            candidateRevision++
            discardPendingCandidates()
            candidateMatches = emptyList()
            candidatesPending = false
            AdaptivePhraseLearning.finishInput(host)
        }
        captureClipboard(recentOnly = true)
        if (restarting && composition.isNotEmpty()) refreshCandidates()
        render()
    }

    override fun onFinishInputView(finishingInput: Boolean) {
        matureEpoch++
        pendingMatureCommit = null
        afterMatureCommit = null
        inputViewActive = false
        candidateRevision++
        discardPendingCandidates()
        candidateUpdateGate.reset()
        cancelVoice()
        sharedInputCore?.resetCorrection()
        correctionLearningEnabled = false
        AdaptivePhraseLearning.finishInput(host)
    }

    private val candidateUpdateGate = CandidateUpdateGate()

    private fun postCandidateUpdate(update: () -> Unit) {
        val guarded = candidateUpdateGate.queued {
            if (!destroyed && inputViewActive) update()
        }
        hintHandler.post {
            guarded()
        }
    }

    private fun handle(action: ImeKeyAction) {
        if (action is ImeKeyAction.CandidateTouch) {
            candidateUpdateGate.setTouchActive(action.active)
            return
        }
        if (pendingMatureCommit != null && action != ImeKeyAction.Clear && action != ImeKeyAction.Hide) {
            return
        }
        val keyStarted = SystemClock.elapsedRealtimeNanos()
        if (!voiceHolding && !voiceFinal && voiceClient != null &&
            action != ImeKeyAction.VoiceStop && action != ImeKeyAction.VoiceCancel &&
            action != ImeKeyAction.VoiceDismiss && action != ImeKeyAction.VoiceStart
        ) {
            if (voiceComposing) runCatching { voiceConnection?.finishComposingText() }
            voiceComposing = false
            voiceRequest++
            voiceClient?.cancel()
            voiceClient = null
            voiceConnection = null
        }
        when (action) {
            is ImeKeyAction.PreeditCursor -> {
                if (selectedPrefix.isEmpty() && composition.all { it in 'a'..'z' }) {
                    spellingCursor = displayedPreedit.take(action.offset).count { it in 'a'..'z' }.coerceAtMost(composition.length)
                    render()
                }
                return
            }
            is ImeKeyAction.T9Digit -> {
                confirmedT9Options = emptyList()
                selectedSegmentReplacement = null
                if (confirmedTail && composition.isNotEmpty()) composition.append('\'')
                if (action.digit in 'a'..'z') {
                    val cursor = spellingCursor.coerceAtMost(composition.length)
                    composition.insert(cursor, action.digit)
                    spellingCursor = cursor + 1
                } else {
                    composition.append(action.digit)
                    spellingCursor = Int.MAX_VALUE
                }
                confirmedTail = false
                typedDigits.append(action.digit)
                refreshCandidates()
            }
            is ImeKeyAction.Text -> {
                if (layout == ImeLayout.Chinese && composition.isEmpty() && action.value.length == 1 && action.value[0] in 'A'..'Z') {
                    composition.append(action.value)
                    refreshCandidates()
                    render()
                    return
                }
                if (layout != ImeLayout.Number && arithmeticInput && action.value.isNotEmpty() &&
                    action.value.all { it in "0123456789.+-*/()" } &&
                    (composition.isEmpty() || arithmeticInput)) {
                    arithmeticInput = true
                    if (composition.length + action.value.length <= 64) composition.append(action.value)
                    refreshCandidates()
                    render()
                    return
                }
                if (layout == ImeLayout.Symbols) {
                    recentSymbols.remove(action.value)
                    recentSymbols.add(0, action.value)
                    if (recentSymbols.size > 28) recentSymbols.removeAt(recentSymbols.lastIndex)
                    host.getSharedPreferences("ime_symbols", Context.MODE_PRIVATE).edit()
                        .putString("recent", JSONArray(recentSymbols).toString()).apply()
                }
                if (layout == ImeLayout.Chinese &&
                    (composition.isNotEmpty() || selectedPrefix.isNotEmpty())) {
                    if (matureCore != null) {
                        afterMatureCommit = { commitSymbol(action.value) }
                        finishComposition()
                        return
                    }
                    finishComposition()
                    commitSymbol(action.value)
                } else {
                    commitSymbol(action.value)
                    if (layout == ImeLayout.English && shiftState == ShiftState.Once) {
                        shiftState = ShiftState.Off
                    }
                }
            }
            is ImeKeyAction.Switch -> {
                if (matureCore != null && (composition.isNotEmpty() || selectedPrefix.isNotEmpty())) {
                    afterMatureCommit = { handle(action) }
                    finishComposition()
                    return
                }
                sharedInputCore?.resetCorrection()
                confirmedT9Options = emptyList()
                selectedSegmentReplacement = null
                selectionHistory.clear()
                if (composition.isNotEmpty() || selectedPrefix.isNotEmpty()) finishComposition()
                layout = action.layout
                if (layout == ImeLayout.Chinese || layout == ImeLayout.English) {
                    textLayout = layout
                }
                if (layout == ImeLayout.Symbols) symbolCategory = 7
                composition.clear()
                confirmedTail = false
                selectedPrefix.clear()
                typedDigits.clear()
                candidates = emptyList()
                candidateRevision++
                discardPendingCandidates()
                candidateMatches = emptyList()
                candidatesPending = false
                learnedPreferred = null
                AdaptivePhraseLearning.cancel()
            }
            ImeKeyAction.Backspace -> {
                if (selectionHistory.isNotEmpty()) {
                    sharedInputCore?.resetCorrection()
                    restoreSelection(selectionHistory.removeLast())
                    refreshCandidates()
                } else if (composition.isNotEmpty()) {
                    val before = composition.toString()
                    confirmedT9Options = emptyList()
                    selectedSegmentReplacement = null
                    val cursor = spellingCursor.coerceAtMost(composition.length)
                    if (cursor == 0) return
                    composition.deleteCharAt(cursor - 1)
                    spellingCursor = cursor - 1
                    confirmedTail = false
                    if (composition.lastOrNull() == '\'') {
                        composition.deleteCharAt(composition.lastIndex)
                        confirmedTail = true
                    }
                    if (typedDigits.isNotEmpty()) typedDigits.deleteCharAt(typedDigits.lastIndex)
                    if (correctionLearningEnabled && selectedPrefix.isEmpty())
                        sharedInputCore?.correctionBackspace(before, composition.toString())
                    else sharedInputCore?.resetCorrection()
                    refreshCandidates()
                } else if (selectedPrefix.isNotEmpty()) {
                    selectedPrefix.clear()
                    confirmedTail = false
                    typedDigits.clear()
                    AdaptivePhraseLearning.cancel()
                } else {
                    deleteFromEditor()
                }
            }
            ImeKeyAction.Clear -> {
                pendingMatureCommit = null
                afterMatureCommit = null
                selectedReading = ""
                sharedInputCore?.resetCorrection()
                composition.clear()
                confirmedT9Options = emptyList()
                selectedSegmentReplacement = null
                selectionHistory.clear()
                confirmedTail = false
                selectedPrefix.clear()
                typedDigits.clear()
                candidates = emptyList()
                candidateRevision++
                discardPendingCandidates()
                candidateMatches = emptyList()
                candidatesPending = false
                learnedPreferred = null
                AdaptivePhraseLearning.cancel()
            }
            ImeKeyAction.Space -> {
                if (composition.isNotEmpty() || selectedPrefix.isNotEmpty()) finishComposition()
                else commit(" ")
            }
            ImeKeyAction.VoiceStart -> startVoice()
            ImeKeyAction.VoiceStop -> stopVoice()
            ImeKeyAction.VoiceCancel, ImeKeyAction.VoiceDismiss -> cancelVoice()
            ImeKeyAction.VoiceConfirm -> Unit
            ImeKeyAction.Enter -> {
                if (composition.isNotEmpty() || selectedPrefix.isNotEmpty()) commitDisplayedPreedit()
                else performEnter()
            }
            ImeKeyAction.Shift -> {
                shiftState = when (shiftState) {
                    ShiftState.Off -> ShiftState.Once
                    ShiftState.Once -> ShiftState.Locked
                    ShiftState.Locked -> ShiftState.Off
                }
            }
            ImeKeyAction.Hide -> hideIme()
            ImeKeyAction.ExpandCandidates -> {
                keyboard.showExpandedCandidates()
                if (keyboard.candidatesExpanded && matureCore != null && composition.isNotEmpty()) refreshCandidates()
            }
            ImeKeyAction.Favorites -> keyboard.showFavorites(loadCategories(), loadItems(), favoriteCategory, ImeBackup.phrases(host))
            ImeKeyAction.HidePanel -> keyboard.hidePanel()
            ImeKeyAction.ClipboardExpand -> {
                hintHandler.removeCallbacks(clearClipboardHint)
                keyboard.showClipboard(clipHistory.toList())
            }
            ImeKeyAction.ClipboardDismiss -> {
                clipboardHint = null
                hintHandler.removeCallbacks(clearClipboardHint)
                keyboard.hidePanel()
            }
            ImeKeyAction.OpenBackup -> {
                host.startActivity(Intent(host, ImeBackupActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            }
            is ImeKeyAction.Candidate -> commitCandidate(action.index)
            is ImeKeyAction.KnowledgeDetails -> {
                knowledgeEntries[action.name]?.takeIf { it.hasDetails() }?.let { keyboard.toggleKnowledge(it) }
            }
            is ImeKeyAction.KnowledgeText -> {
                keyboard.hidePanel()
                commit(selectedPrefix.toString() + action.text)
                selectedPrefix.clear()
                typedDigits.clear()
                composition.clear()
                confirmedTail = false
                candidates = emptyList()
                candidateRevision++
                discardPendingCandidates()
                candidateMatches = emptyList()
                knowledgeEntries = emptyMap()
                AdaptivePhraseLearning.cancel()
            }
            is ImeKeyAction.Segment -> {
                selectionHistory.addLast(selectionSnapshot())
                sharedInputCore?.resetCorrection()
                if (composition.any { it in '2'..'9' }) {
                    confirmedT9Options = displayedSegments
                }
                composition.setLength(0)
                composition.append(action.replacement)
                selectedSegmentReplacement = action.replacement
                confirmedTail = composition.isNotEmpty() && composition.none { it in '2'..'9' } &&
                    composition.last() in 'a'..'z'
                refreshCandidates()
            }
            is ImeKeyAction.SymbolCategory -> symbolCategory = action.index
            is ImeKeyAction.FavoriteCategory -> {
                favoriteCategory = action.id
                keyboard.showFavorites(loadCategories(), loadItems(), favoriteCategory, ImeBackup.phrases(host))
            }
            is ImeKeyAction.FavoriteText -> {
                keyboard.hidePanel()
                commit(action.text)
            }
            is ImeKeyAction.FavoriteFile -> {
                keyboard.hidePanel()
                commitFile(action.uri, action.mime, action.name)
            }
            is ImeKeyAction.AddClipboardFavorite -> {
                val text = action.text.trim()
                if (text.isNotEmpty()) {
                    val saved = runCatching { ZhuFavoritesClient.addText(host, text) }.isSuccess
                    Toast.makeText(host,
                        if (saved) "已加入专注输入法收藏" else "收藏失败，请重试",
                        Toast.LENGTH_SHORT).show()
                }
            }
            is ImeKeyAction.CommitClipboard -> {
                hintHandler.removeCallbacks(clearClipboardHint)
                clearClipboardHint.run()
                keyboard.hidePanel()
                commit(action.text)
            }
        }
        val beforeRender = SystemClock.elapsedRealtimeNanos()
        render()
        val keyMillis = (SystemClock.elapsedRealtimeNanos() - keyStarted) / 1_000_000
        ImePerformance.record(host, "key", composition.length, keyMillis)
        if (keyMillis >= 16) Log.w("ZhuImePerf",
            "key=${action.javaClass.simpleName} length=${composition.length} mainMs=$keyMillis " +
                "prepareMs=${(beforeRender - keyStarted) / 1_000_000} " +
                "renderMs=${(SystemClock.elapsedRealtimeNanos() - beforeRender) / 1_000_000}")
    }

    private fun refreshCandidates() {
        if (destroyed || !inputViewActive) return
        val raw = composition.toString()
        val samePreeditInput = displayedRaw == raw && displayedPreedit.isNotEmpty()
        if (correctionLearningEnabled) AdaptivePhraseLearning.observe(host, typedDigits.toString())
        val revision = ++candidateRevision
        discardPendingCandidates()
        knowledgeEntries = emptyMap()
        learnedPreferred = null
        displayedRaw = raw
        val readyDictionary = dictionary
        if (raw.isEmpty()) arithmeticInput = false
        if (arithmeticInput) {
            displayedPreedit = raw
            displayedSegments = emptyList()
            candidatesPending = false
            candidateMatches = listOf(PinyinDictionary.Candidate(raw, ""))
            candidates = listOf(raw)
            val core = sharedInputCore
            val connection = host.currentInputConnection
            val prefixAtQueue = selectedPrefix.toString()
            val task = Runnable {
                val results = core?.candidates(if (raw.all { it in "0123456789." }) "=$raw" else raw).orEmpty()
                val choices = results.ifEmpty { listOf(PinyinDictionary.Candidate(raw, "")) }
                postCandidateUpdate {
                    if (revision == candidateRevision && raw == composition.toString() &&
                        connection === host.currentInputConnection && prefixAtQueue == selectedPrefix.toString()) {
                        candidateMatches = choices
                        candidates = choices.map { it.word }
                        render()
                    }
                }
            }
            candidateWorker.execute(task)
            return
        }
        if (matureCore == null && composition.any { it in '2'..'9' }) {
            candidateMatches = emptyList()
            candidates = emptyList()
            candidatesPending = true
            return
        }
        displayedPreedit = if (samePreeditInput) displayedPreedit else when {
            raw.none { it in '2'..'9' } -> raw.replace('\'', ' ')
            else -> readyDictionary?.instantPreedit(raw) ?: coldPreedit(raw)
        }
        displayedSegments = emptyList()
        if (raw.isEmpty()) {
            candidates = emptyList()
            candidateMatches = emptyList()
            candidatesPending = false
            learnedPreferred = null
            knowledgeEntries = emptyMap()
            return
        }
        val confirmedOptions = confirmedT9Options.toList()
        val baseSegments = when {
            readyDictionary == null -> emptyList()
            raw.any { it in '2'..'9' } -> T9Candidates.resolvePending(raw, false, readyDictionary.syllables())
                .map { it.label to it.replacement }
            '\'' in raw -> T9Candidates.resolvePending(raw, true, readyDictionary.syllables())
                .map { it.label to it.replacement }
            raw.all { it in 'a'..'z' } -> readyDictionary.letterSegments(raw)
            else -> emptyList()
        }
        displayedSegments = if ('\'' in raw && raw.none { it in '2'..'9' })
            (baseSegments + confirmedOptions.filter { (_, replacement) ->
                replacement.startsWith(raw.substringBeforeLast('\'') + "'")
            }).distinctBy { it.second }
        else baseSegments
        if (readyDictionary == null && sharedInputCore == null) {
            candidateMatches = previewCandidates(raw)
            candidates = candidateMatches.map { it.label.ifEmpty { it.word }.removeSuffix("〔纠错〕") }
            candidatesPending = false
            return
        }
        val digits = typedDigits.toString()
        val prefixAtQueue = selectedPrefix.toString()
        val hasPrefix = prefixAtQueue.isNotEmpty()
        val connection = host.currentInputConnection
        val coreAtQueue = sharedInputCore
        val immediateMatches: List<PinyinDictionary.Candidate>? = null
        candidateMatches = previewCandidates(raw).ifEmpty { readyDictionary?.instantCandidates(raw).orEmpty() }
        val candidateLimit = if (keyboard.candidatesExpanded) Int.MAX_VALUE else 16
        val immediatePreedit = displayedPreedit
        candidates = candidateMatches.map { it.label.ifEmpty { it.word }.removeSuffix("〔纠错〕") }
        candidatesPending = matureCore != null
        val queued = SystemClock.elapsedRealtimeNanos()
        val task = Runnable {
            if (revision != candidateRevision) return@Runnable
            val started = SystemClock.elapsedRealtimeNanos()
            val queueMillis = (started - queued) / 1_000_000
            val matureAtQueue = matureCore
            val preferred = if (hasPrefix || matureAtQueue != null) null else AdaptivePhraseLearning.preferred(host, digits)
            val afterPreferred = SystemClock.elapsedRealtimeNanos()
            val entries = if (matureAtQueue != null) emptyMap() else knowledgeLibrary?.lookup(raw)?.associateBy { it.name }.orEmpty()
            val afterKnowledge = SystemClock.elapsedRealtimeNanos()
            val localChanged = if (matureAtQueue != null) false else coreAtQueue?.importLocalLearning(ImeSync.localSnapshot(host)) ?: false
            val accountChanged = if (matureAtQueue != null) false else coreAtQueue?.importAccountLearning(ImeSync.accountLearning(host)) ?: false
            val reuseImmediate = immediateMatches != null && coreAtQueue === sharedInputCore &&
                !localChanged && !accountChanged
            val matureResult = runCatching { matureAtQueue?.query(raw, prefixAtQueue, candidateLimit) }.getOrElse {
                hintHandler.post { if (!destroyed && revision==candidateRevision) {
                    candidatesPending=false
                    Toast.makeText(host,"候选查询未完成，请删除后重试",Toast.LENGTH_SHORT).show()
                } }
                return@Runnable
            }
            val resolved = matureResult?.candidates ?: if (readyDictionary == null) {
                coreAtQueue?.candidates(raw, context = prefixAtQueue).orEmpty()
            } else resolveCandidates(readyDictionary, raw, preferred, entries.keys.toList(),
                if (reuseImmediate) immediateMatches else null, prefixAtQueue)
            val afterCandidates = SystemClock.elapsedRealtimeNanos()
            val preedit = matureResult?.preedit?.takeUnless {
                raw.any { it in '2'..'9' } && it.any(Char::isDigit)
            } ?: immediatePreedit
            val afterPreedit = SystemClock.elapsedRealtimeNanos()
            val resolvedSegments = matureResult?.segments ?: coreAtQueue?.segments(raw) ?: baseSegments
            val computeMillis = (SystemClock.elapsedRealtimeNanos() - started) / 1_000_000
            val postedAt = SystemClock.elapsedRealtimeNanos()
            ImePerformance.record(host, "candidate", raw.length, computeMillis, queueMillis)
            if (queueMillis >= 16 || computeMillis >= 16) Log.w("ZhuImePerf",
                "candidateLength=${raw.length} queueMs=$queueMillis computeMs=$computeMillis " +
                    "learnMs=${(afterPreferred - started) / 1_000_000} " +
                    "knowledgeMs=${(afterKnowledge - afterPreferred) / 1_000_000} " +
                    "dictionaryMs=${(afterCandidates - afterKnowledge) / 1_000_000} " +
                    "preeditMs=${(afterPreedit - afterCandidates) / 1_000_000}")
            postCandidateUpdate {
                val applyStarted = SystemClock.elapsedRealtimeNanos()
                if (destroyed) return@postCandidateUpdate
                if (revision != candidateRevision || raw != composition.toString() ||
                    prefixAtQueue != selectedPrefix.toString() ||
                    connection !== host.currentInputConnection) return@postCandidateUpdate
                val nextCandidates = resolved.map { it.label.ifEmpty { it.word }.removeSuffix("〔纠错〕") }
                val visibleChanged = candidates != nextCandidates || displayedPreedit != preedit || displayedSegments != resolvedSegments
                candidateMatches = resolved
                candidates = nextCandidates
                candidatesPending = false
                pendingCandidateTask = null
                learnedPreferred = preferred
                knowledgeEntries = entries
                displayedPreedit = preedit
                displayedSegments = resolvedSegments
                if (visibleChanged) render()
                ImePerformance.record(host, "candidateDelivery", raw.length,
                    (applyStarted - postedAt) / 1_000_000)
                ImePerformance.record(host, "candidateApply", raw.length,
                    (SystemClock.elapsedRealtimeNanos() - applyStarted) / 1_000_000)
            }
        }
        pendingCandidateTask = task
        candidateWorker.execute(task)
    }

    private fun discardPendingCandidates() {
        pendingCandidateTask?.let(candidateWorker::remove)
        pendingCandidateTask = null
    }

    private val coldPhonetics by lazy {
        host.assets.open("ime/t9_syllable_preview.tsv").bufferedReader(Charsets.UTF_8).useLines { lines ->
            PinyinDictionary(lines.mapNotNull { line ->
                val parts = line.split('\t')
                if (parts.size != 3) null else PinyinDictionary.Entry(
                    parts[1], parts[1], parts[1], parts[0], parts[2].toInt())
            }.toList())
        }
    }

    private fun coldPreedit(raw: String): String =
        raw.split('\'').joinToString(" ") { part ->
            coldPreview.preedits[part] ?: coldPhonetics.instantPreedit(part)
        }.trim()

    private fun previewCandidates(raw: String): List<PinyinDictionary.Candidate> =
        (coldPreview.candidates[raw] ?: coldPreview.letterCandidates[raw]).orEmpty()
            .map { PinyinDictionary.Candidate(it, "") }

    private fun resolveCandidates(dictionary: PinyinDictionary, raw: String, preferred: String?,
                                  knowledge: List<String>, immediate: List<PinyinDictionary.Candidate>? = null,
                                  context: String = selectedPrefix.toString()): List<PinyinDictionary.Candidate> {
        matureCore?.let { return it.query(raw,context).candidates }
        val resolveStarted = SystemClock.elapsedRealtimeNanos()
        val unique = LinkedHashMap<String, PinyinDictionary.Candidate>()
        val learning = if (sharedInputCore == null)
            host.getSharedPreferences("adaptive_phrases", Context.MODE_PRIVATE).all else emptyMap()
        val afterPrefs = SystemClock.elapsedRealtimeNanos()
        val sharedCandidates = immediate ?: sharedInputCore?.candidates(raw, context = context)
        val afterCore = SystemClock.elapsedRealtimeNanos()
        if ((afterCore - resolveStarted) / 1_000_000 >= 16) Log.w("ZhuImePerf",
            "resolveLength=${raw.length} prefsMs=${(afterPrefs - resolveStarted) / 1_000_000} " +
                "coreQueryMs=${(afterCore - afterPrefs) / 1_000_000}")
        if (sharedCandidates == null) {
            preferred?.takeIf { dictionary.matchesLearnedCandidate(raw, it) }?.let {
                unique[it] = PinyinDictionary.Candidate(it, "")
            }
            knowledge.forEach { unique.putIfAbsent(it, PinyinDictionary.Candidate(it, "")) }
        }
        (sharedCandidates ?: dictionary.candidates(raw,
            selectedCount = { maxOf(learning["selected_$it"] as? Int ?: 0,
                                    ImeSync.selectedCount(host, it)) },
            trace = { stage, millis ->
                if (millis >= 20) Log.w("ZhuImePerf", "candidateLength=${raw.length} $stage=${millis}ms")
            },
        ))
            .forEach { unique.putIfAbsent(it.word, it) }
        if (unique.isEmpty()) {
            val visible = sharedInputCore?.preedit(raw) ?: dictionary.displayPreedit(raw)
            unique[visible] = PinyinDictionary.Candidate(visible, "")
        }
        val result = unique.values.toMutableList()
        return result
    }

    private fun commitCandidate(index: Int) {
        if (candidatesPending) return
        val chosen = candidateMatches.getOrNull(index) ?: return
        if (arithmeticInput) {
            if (commit(chosen.word)) clearComposition()
            return
        }
        if (chosen.mature) {
            val remaining = chosen.suffix
            if (remaining.isEmpty()) {
                val result = selectedPrefix.toString() + chosen.word
                val reading = listOf(selectedReading,chosen.reading).filter { it.isNotEmpty() }.joinToString("'")
                commitMature(result,reading)
            } else {
                selectionHistory.addLast(selectionSnapshot())
                selectedReading = listOf(selectedReading,chosen.reading).filter { it.isNotEmpty() }.joinToString("'")
                appendSelectedWord(chosen.word)
                composition.clear().append(remaining)
                confirmedTail = false
                refreshCandidates()
            }
            return
        }
        if (host.currentInputConnection == null) return
        val feedbackCode = composition.toString()
        val skippedVisible = keyboard.visibleCandidateIndicesBefore(index).mapNotNull { candidateMatches.getOrNull(it)?.word }
        fun recordFeedback() {
            if (correctionLearningEnabled) sharedInputCore?.recordCandidateChoice(feedbackCode, chosen.word, skippedVisible)
        }
        val remaining = chosen.suffix
        if (remaining.isEmpty() || remaining == composition.toString()) {
            val result = CandidateText.merge(selectedPrefix.toString(), chosen.word)
            if (!commit(result)) return
            recordFeedback()
            if (correctionLearningEnabled && (selectedPrefix.isEmpty() || chosen.label.endsWith("〔纠错〕")))
                sharedInputCore?.confirmCorrection(composition.toString(), chosen.word)
            else sharedInputCore?.resetCorrection()
            if (correctionLearningEnabled && !chosen.label.endsWith("〔纠错〕"))
                AdaptivePhraseLearning.selectedCode(host, composition.toString(), chosen.word)
            if (correctionLearningEnabled) {
                AdaptivePhraseLearning.selectedWord(host, chosen.word)
                sharedInputCore?.recordSelection(chosen.word)
                AdaptivePhraseLearning.committed(result)
            }
            clearComposition()
            return
        }
        recordFeedback()
        selectionHistory.addLast(selectionSnapshot())
        sharedInputCore?.resetCorrection()
        if (correctionLearningEnabled) {
            AdaptivePhraseLearning.selectedWord(host, chosen.word)
            sharedInputCore?.recordSelection(chosen.word)
        }
        appendSelectedWord(chosen.word)
        composition.clear()
        composition.append(remaining)
        selectedSegmentReplacement = remaining
        confirmedT9Options = emptyList()
        confirmedTail = remaining.isNotEmpty() && remaining.none { it in '2'..'9' } &&
            remaining.last() in 'a'..'z'
        refreshCandidates()
    }

    private fun commitMature(text:String,reading:String) {
        val connection=host.currentInputConnection ?: return
        val pending=PendingMatureCommit(text,reading,connection,matureEpoch)
        pendingMatureCommit=pending
        if (!correctionLearningEnabled) {
            if (connection.commitText(text,1)) { pendingMatureCommit=null;clearComposition();render();val next=afterMatureCommit;afterMatureCommit=null;next?.invoke() }
            else pendingMatureCommit=null
            return
        }
        candidateWorker.execute {
            if (pending.epoch != matureEpoch || connection !== host.currentInputConnection) return@execute
            val before=runCatching { connection.getTextBeforeCursor(32,0)?.toString() }.getOrNull()
            hintHandler.post {
                if (pendingMatureCommit !== pending || pending.epoch != matureEpoch || connection !== host.currentInputConnection) return@post
                if (!connection.commitText(text,1)) { pendingMatureCommit=null;return@post }
                candidateWorker.execute {
                    if (pending.epoch != matureEpoch || connection !== host.currentInputConnection) return@execute
                    val expected=before?.plus(text)
                    val actual=runCatching { connection.getTextBeforeCursor((expected?.length ?: text.length),0)?.toString() }.getOrNull()
                    hintHandler.post verify@{
                        if (pendingMatureCommit !== pending || pending.epoch != matureEpoch || connection !== host.currentInputConnection) return@verify
                        if (expected != null && actual == expected) {
                            pending.matched=true
                            if (pending.ended) finishMatureCommit(pending)
                        } else if (actual != null && expected != null) {
                    pendingMatureCommit=null
                        }
                    }
                }
            }
        }
    }

    private fun finishMatureCommit(pending:PendingMatureCommit) {
        if (pendingMatureCommit !== pending) return
        pendingMatureCommit=null
        val core=matureCore
        val learn=correctionLearningEnabled && host.getSharedPreferences("ime_sync",Context.MODE_PRIVATE).getBoolean("matureLearningEnabled",true)
        clearComposition()
        render()
        val next=afterMatureCommit
        afterMatureCommit=null
        next?.invoke()
        if (learn && core != null) candidateWorker.execute {
            val saved = runCatching { core.learn(pending.text,pending.reading) }.onFailure {
                LearningDiagnostics.failure(host, "local_learn_save", it)
                val knownErrors = setOf("learning capacity reached", "learning document too large",
                    "learning lock failed", "learning read failed", "invalid learning reading",
                    "learning input rejected", "learning path required", "invalid learned reading",
                    "save write failed", "atomic snapshot save failed", "snapshot section too large",
                    "snapshot write failed", "snapshot flush failed", "snapshot replace failed",
                    "unsupported learning format", "snapshot checksum mismatch", "Check failed.")
                // Arbitrary exception messages and stack traces may contain user data.
                val reason = it.message?.takeIf { message -> message in knownErrors } ?: "unclassified"
                Log.e("FocusImeLearning", "stage=local_learn_save type=${it.javaClass.simpleName} reason=$reason")
                hintHandler.post { if (!destroyed) Toast.makeText(host,"文字已上屏，学习保存失败",Toast.LENGTH_SHORT).show() }
            }.isSuccess
            if (saved) runCatching { ImeSync.schedule(host) }.onFailure {
                LearningDiagnostics.failure(host, "sync_schedule", it)
                Log.e("FocusImeLearning", "stage=sync_schedule type=${it.javaClass.simpleName}")
                hintHandler.post { if (!destroyed) Toast.makeText(host,"学习已保存，同步暂未启动",Toast.LENGTH_SHORT).show() }
            }
        }
    }

    private fun finishComposition() {
        if (!arithmeticInput && matureCore != null && composition.isNotEmpty()) {
            val core=matureCore ?: return
            val raw=composition.toString()
            val prefix=selectedPrefix.toString()
            val readingPrefix=selectedReading
            val revision=++candidateRevision
            discardPendingCandidates()
            val connection=host.currentInputConnection
            candidateWorker.execute {
                var remaining=raw
                var text=prefix
                val readings=mutableListOf(readingPrefix).filter { it.isNotEmpty() }.toMutableList()
                while (remaining.isNotEmpty()) {
                    val candidate=core.query(remaining,text).candidates.firstOrNull() ?: break
                    if (candidate.suffix == remaining) break
                    text+=candidate.word
                    readings.add(candidate.reading)
                    remaining=candidate.suffix
                }
                hintHandler.post {
                    if (revision==candidateRevision && connection===host.currentInputConnection && raw==composition.toString() && remaining.isEmpty())
                        commitMature(text,readings.joinToString("'"))
                }
            }
            return
        }
        if (arithmeticInput) {
            commitCandidate(0)
            return
        }
        val correctionCode = composition.toString()
        val canLearnCorrection = correctionLearningEnabled && selectedPrefix.isEmpty()
        candidateRevision++
        discardPendingCandidates()
        val readyDictionary = dictionary
        if (readyDictionary == null) {
            val result = selectedPrefix.toString() + composition.toString()
            if (result.isNotEmpty() && commit(result)) clearComposition()
            return
        }
        var remaining = composition.toString()
        var result = selectedPrefix.toString()
        var useDisplayed = displayedRaw == remaining && !candidatesPending
        var firstSegment = true
        while (remaining.isNotEmpty()) {
            val previous = remaining
            val chosen = (if (useDisplayed) candidateMatches.firstOrNull() else null)
                ?: resolveCandidates(readyDictionary, previous,
                    if (firstSegment) learnedPreferred else null,
                    if (firstSegment) knowledgeEntries.keys.toList() else emptyList()).firstOrNull()
                ?: break
            firstSegment = false
            useDisplayed = false
            result = CandidateText.merge(result, chosen.word)
            remaining = ""
            if (chosen.suffix == previous) break
            remaining = chosen.suffix
        }
        if (remaining.isNotEmpty()) result +=
            sharedInputCore?.preedit(remaining) ?: readyDictionary.displayPreedit(remaining)
        if (result.isNotEmpty() && commit(result)) {
            if (canLearnCorrection) sharedInputCore?.confirmCorrection(correctionCode, result)
            else sharedInputCore?.resetCorrection()
            if (correctionLearningEnabled) AdaptivePhraseLearning.committed(result)
            clearComposition()
        }
    }

    private fun commitDisplayedPreedit() {
        val raw = composition.toString()
        val preedit = if (raw.isEmpty()) "" else if (displayedRaw == raw) displayedPreedit else
            sharedInputCore?.preedit(raw) ?: dictionary?.displayPreedit(raw) ?: coldPreedit(raw)
        val text = selectedPrefix.toString() + preedit
        if (text.isNotEmpty() && commit(text)) {
            AdaptivePhraseLearning.cancel()
            clearComposition()
        }
    }

    private fun clearComposition() {
        selectedReading = ""
        spellingCursor = Int.MAX_VALUE
        arithmeticInput = false
        sharedInputCore?.resetCorrection()
        candidateRevision++
        discardPendingCandidates()
        confirmedT9Options = emptyList()
        selectedSegmentReplacement = null
        selectionHistory.clear()
        selectedPrefix.clear()
        typedDigits.clear()
        composition.clear()
        confirmedTail = false
        candidates = emptyList()
        candidateMatches = emptyList()
        candidatesPending = false
        learnedPreferred = null
        knowledgeEntries = emptyMap()
        if (correctionLearningEnabled) AdaptivePhraseLearning.observe(host, "")
        else AdaptivePhraseLearning.cancel()
    }

    private fun selectionSnapshot() = SelectionSnapshot(
        composition.toString(), selectedPrefix.toString(), confirmedTail,
        confirmedT9Options.toList(), typedDigits.toString(), selectedSegmentReplacement,
        selectedReading,
    )

    private fun restoreSelection(snapshot: SelectionSnapshot) {
        composition.clear().append(snapshot.composition)
        selectedPrefix.clear().append(snapshot.prefix)
        confirmedTail = snapshot.confirmedTail
        confirmedT9Options = snapshot.options
        typedDigits.clear().append(snapshot.digits)
        selectedSegmentReplacement = snapshot.selectedSegment
        selectedReading = snapshot.reading
    }

    private fun appendSelectedWord(word: String) {
        val merged = CandidateText.merge(selectedPrefix.toString(), word)
        selectedPrefix.clear()
        selectedPrefix.append(merged)
    }

    private fun commitFirstOrText(fallback: String) {
        finishComposition()
        commit(fallback)
    }

    private fun commitSymbol(text: String): Boolean {
        val pairs = mapOf("“" to "”", "‘" to "’", "《" to "》", "（" to "）",
            "【" to "】", "「" to "」", "『" to "』")
        val connection = host.currentInputConnection ?: return false
        val close = if (layout != ImeLayout.English) pairs[text] else null
        if (layout != ImeLayout.English && connection.getSelectedText(0).isNullOrEmpty()) {
            val after = connection.getTextAfterCursor(1, 0)?.toString()
            if (after != null && (text == after && text in pairs.values || close == after)) {
                val extracted = connection.getExtractedText(android.view.inputmethod.ExtractedTextRequest(), 0)
                if (extracted != null) {
                    val next = extracted.startOffset + extracted.selectionStart + 1
                    return connection.setSelection(next, next)
                }
            }
        }
        if (close == null) return commit(text)
        val before = connection.getExtractedText(android.view.inputmethod.ExtractedTextRequest(), 0)
            ?: return commit(text)
        val position = before.startOffset + before.selectionStart + text.length
        return runCatching {
            connection.beginBatchEdit()
            try {
                if (!connection.commitText(text + close, 1)) false
                else connection.setSelection(position, position)
            } finally { connection.endBatchEdit() }
        }.getOrDefault(false)
    }

    private fun commit(text: String): Boolean {
        val connection = host.currentInputConnection ?: return false
        return runCatching { connection.commitText(text, 1) }.getOrDefault(false)
    }

    private fun startVoice() {
        cancelVoice()
        if (composition.isNotEmpty() || selectedPrefix.isNotEmpty()) {
            Toast.makeText(host, "请先完成当前拼音输入", Toast.LENGTH_SHORT).show()
            return
        }
        if (host.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            Toast.makeText(host, "请允许麦克风，授权后重新长按", Toast.LENGTH_SHORT).show()
            host.startActivity(Intent(host, VoicePermissionActivity::class.java)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            return
        }
        voiceConnection = host.currentInputConnection
        if (voiceConnection == null) {
            Toast.makeText(host, "输入框暂不可用，请点回输入框", Toast.LENGTH_SHORT).show()
            return
        }
        keyboard.hidePanel()
        val request = ++voiceRequest
        voiceHolding = true
        voiceFinal = false
        voiceText = ""
        voiceClient = ImeStreamingAsrClient(
            context = host,
            onPartial = { partial ->
                if (request == voiceRequest && !voiceFinal) {
                    voiceText = partial
                    if (partial.isNotBlank() && !updateVoiceComposing(partial)) {
                        cancelVoice()
                        Toast.makeText(host, "输入框暂不可用，请重新长按", Toast.LENGTH_SHORT).show()
                    } else if (voiceHolding) keyboard.showVoiceListening(voiceText)
                }
            },
            onFinal = { final ->
                if (request == voiceRequest) {
                    hintHandler.removeCallbacks(voiceTimeout)
                    voiceFinal = true
                    voiceText = final
                    if (final.isNotBlank()) {
                        if (!finishVoiceComposing(final)) {
                            cancelVoice()
                            Toast.makeText(host, "输入框暂不可用，请重新长按", Toast.LENGTH_SHORT).show()
                        }
                    } else {
                        clearVoiceComposing()
                        Toast.makeText(host, "没听清，请重新长按", Toast.LENGTH_SHORT).show()
                    }
                    if (!voiceHolding) keyboard.hideVoice()
                }
            },
            onError = { message ->
                if (request == voiceRequest) {
                    hintHandler.removeCallbacks(voiceTimeout)
                    voiceFinal = true
                    if (voiceText.isNotBlank()) finishVoiceComposing(voiceText)
                    else clearVoiceComposing()
                    voiceText = ""
                    keyboard.hideVoice()
                    Toast.makeText(host, message, Toast.LENGTH_SHORT).show()
                }
            },
        )
        keyboard.showVoiceListening("")
        voiceClient?.start()
    }

    private fun stopVoice() {
        if (!voiceHolding) return
        voiceHolding = false
        keyboard.hideVoice()
        if (!voiceFinal) {
            hintHandler.postDelayed(voiceTimeout, 10_000L)
            voiceClient?.stop()
        }
    }

    private fun updateVoiceComposing(text: String): Boolean {
        val connection = voiceConnection ?: return false
        val updated = runCatching { connection.setComposingText(text, 1) }.getOrDefault(false)
        if (updated) voiceComposing = true
        return updated
    }

    private fun finishVoiceComposing(text: String): Boolean {
        val connection = voiceConnection ?: return false
        if (!updateVoiceComposing(text)) return false
        val finished = runCatching { connection.finishComposingText() }.getOrDefault(false)
        if (finished) voiceComposing = false
        return finished
    }

    private fun clearVoiceComposing() {
        if (!voiceComposing) return
        val connection = voiceConnection ?: return
        runCatching {
            connection.setComposingText("", 1)
            connection.finishComposingText()
        }
        voiceComposing = false
    }

    private fun cancelVoice() {
        hintHandler.removeCallbacks(voiceTimeout)
        voiceRequest++
        voiceHolding = false
        voiceFinal = false
        voiceText = ""
        clearVoiceComposing()
        voiceConnection = null
        voiceClient?.cancel()
        voiceClient = null
        if (::keyboard.isInitialized) keyboard.hideVoice()
    }

    private fun deleteFromEditor() {
        val connection = host.currentInputConnection ?: return
        if (host.currentInputEditorInfo?.packageName == "com.tencent.mm") {
            connection.sendKeyEvent(android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.KEYCODE_DEL))
            connection.sendKeyEvent(android.view.KeyEvent(android.view.KeyEvent.ACTION_UP, android.view.KeyEvent.KEYCODE_DEL))
            return
        }
        if (!connection.getSelectedText(0).isNullOrEmpty()) {
            connection.commitText("", 1)
        } else {
            val left = connection.getTextBeforeCursor(1, 0)?.toString()
            val right = connection.getTextAfterCursor(1, 0)?.toString()
            val pairs = mapOf("“" to "”", "‘" to "’", "《" to "》", "（" to "）", "【" to "】", "「" to "」", "『" to "』")
            if (left != null && pairs[left] != null && pairs[left] == right) {
                connection.deleteSurroundingText(1, 1)
                return
            }
            val before = connection.getTextBeforeCursor(64, InputConnection.GET_TEXT_WITH_STYLES)
            val length = before?.let(VisibleCharacterDeletion::utf16Length) ?: 1
            if (!connection.deleteSurroundingText(length, 0)) {
                connection.deleteSurroundingTextInCodePoints(1, 0)
            }
        }
    }

    private fun commitFile(uri: Uri, mime: String, name: String) {
        val connection = host.currentInputConnection ?: return
        if (Build.VERSION.SDK_INT < 25) {
            Toast.makeText(host, "当前应用不支持发送收藏文件", Toast.LENGTH_SHORT).show()
            return
        }
        if (runCatching { ZhuFavoritesClient.grantWechat(host, uri) }.isFailure) {
            Toast.makeText(host, "文件授权失败，请重试", Toast.LENGTH_SHORT).show()
            return
        }
        val description = ClipDescription(name, arrayOf(mime.ifBlank { "application/octet-stream" }))
        val info = InputContentInfo(uri, description, null)
        val granted = runCatching {
            connection.commitContent(
                info,
                InputConnection.INPUT_CONTENT_GRANT_READ_URI_PERMISSION,
                null,
            )
        }.getOrDefault(false)
        if (!granted) Toast.makeText(host, "当前应用未接收收藏文件", Toast.LENGTH_SHORT).show()
    }

    private fun performEnter() {
        val info = host.currentInputEditorInfo
        val action = info?.imeOptions?.and(EditorInfo.IME_MASK_ACTION) ?: EditorInfo.IME_ACTION_UNSPECIFIED
        if (info != null &&
            info.imeOptions and EditorInfo.IME_FLAG_NO_ENTER_ACTION == 0 &&
            action != EditorInfo.IME_ACTION_UNSPECIFIED &&
            action != EditorInfo.IME_ACTION_NONE
        ) {
            host.currentInputConnection?.performEditorAction(action)
        } else {
            commit("\n")
        }
    }

    private fun hideIme() {
        host.requestHideSelf(0)
        val manager = host.getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager
        host.window?.window?.decorView?.windowToken?.let { manager.hideSoftInputFromWindow(it, 0) }
    }

    private fun render() {
        if (!::keyboard.isInitialized) return
        keyboard.setLayout(layout, shiftState,
            if (composition.isNotEmpty() || selectedPrefix.isNotEmpty()) "确定" else enterLabel)
        keyboard.setSymbolCategory(symbolCategory, recentSymbols)
        keyboard.setComposition(
            selectedPrefix.toString() + if (displayedRaw == composition.toString()) displayedPreedit else composition.toString(),
            selectedPrefix.isNotEmpty() || composition.isNotEmpty(),
        )
        keyboard.setCandidates(
            // Candidate order follows the shared core.
            candidateMatches.map { candidate -> candidate.label.ifEmpty { candidate.word }.removeSuffix("〔纠错〕") },
            knowledgeEntries.filterValues { it.hasDetails() }.keys,
            selectedPrefix.toString() + "|" + composition.toString(),
        )
        keyboard.setSegments(if (displayedRaw == composition.toString()) displayedSegments else emptyList(), selectedSegmentReplacement)
        val cursorEnabled = selectedPrefix.isEmpty() && composition.isNotEmpty() && composition.all { it in 'a'..'z' }
        var displayCursor = -1
        if (cursorEnabled) {
            val target = spellingCursor.coerceAtMost(composition.length)
            val shown = if (displayedRaw == composition.toString()) displayedPreedit else composition.toString()
            var letters = 0
            displayCursor = 0
            while (displayCursor < shown.length && letters < target) {
                if (shown[displayCursor] in 'a'..'z') ++letters
                ++displayCursor
            }
        }
        keyboard.setCompositionCursor(displayCursor)
        keyboard.setClipboardHint(clipboardHint)
    }

    private fun captureClipboard(recentOnly: Boolean = false) {
        if (recentOnly) ImeClipboardSync.captureRecent()
        val clip = clipboard.primaryClip ?: return
        if (clip.itemCount <= 0) return
        if (recentOnly && Build.VERSION.SDK_INT >= 26 &&
            System.currentTimeMillis() - clip.description.timestamp > 15_000L
        ) {
            clipboardHint = null
            return
        }
        ImeClipboardSync.captureLocal(clip)
        val text = clip.getItemAt(0).coerceToText(host)?.toString()?.trim().orEmpty()
        if (text.isEmpty()) return
        if (clipHistory.firstOrNull() != text) {
            clipHistory.remove(text)
            clipHistory.add(0, text)
            while (clipHistory.size > 20) clipHistory.removeAt(clipHistory.lastIndex)
            saveClipHistory()
        }
        clipboardHint = text
        hintHandler.removeCallbacks(clearClipboardHint)
        hintHandler.postDelayed(clearClipboardHint, 10_000L)
        if (::keyboard.isInitialized) keyboard.setClipboardHint(text)
    }

    private fun loadClipHistory() {
        val raw = host.getSharedPreferences("ime_clipboard", Context.MODE_PRIVATE).getString("items", "[]") ?: "[]"
        val array = runCatching { JSONArray(raw) }.getOrElse { JSONArray() }
        clipHistory.clear()
        for (index in 0 until array.length()) clipHistory.add(array.optString(index))
    }

    private fun saveClipHistory() {
        val array = JSONArray()
        clipHistory.forEach { array.put(it) }
        host.getSharedPreferences("ime_clipboard", Context.MODE_PRIVATE).edit().putString("items", array.toString()).apply()
    }

    private fun loadCategories(): List<ZhuFavoritesClient.Category> = ZhuFavoritesClient.categories(host)

    private fun loadItems(): List<ZhuFavoritesClient.Item> = ZhuFavoritesClient.items(host)

    private fun enterLabelFor(info: EditorInfo?): String {
        if (info != null && info.imeOptions and EditorInfo.IME_FLAG_NO_ENTER_ACTION != 0)
            return "换行"
        val action = info?.imeOptions?.and(EditorInfo.IME_MASK_ACTION) ?: EditorInfo.IME_ACTION_UNSPECIFIED
        return when (action) {
            EditorInfo.IME_ACTION_GO -> "前往"
            EditorInfo.IME_ACTION_SEARCH -> "搜索"
            EditorInfo.IME_ACTION_SEND -> "发送"
            EditorInfo.IME_ACTION_NEXT -> "下一项"
            EditorInfo.IME_ACTION_DONE -> "完成"
            else -> "换行"
        }
    }
}
