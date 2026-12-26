package co.heyin.xiaozhu.ime

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Canvas
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.StateListDrawable
import android.graphics.Typeface
import android.os.Handler
import android.os.Looper
import android.text.TextUtils
import android.util.LruCache
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.ListView
import android.widget.BaseAdapter
import com.doubao.ime.app.ZhuFavoritesClient
import co.heyin.xiaozhu.imefeature.R
import com.doubao.ime.app.KnowledgeParser

class ZhuKeyboardView(context: Context) : LinearLayout(context) {
    fun interface Listener {
        fun onAction(action: ImeKeyAction)
    }

    var listener: Listener? = null

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_DOWN)
            listener?.onAction(ImeKeyAction.CandidateTouch(true))
        return try { super.dispatchTouchEvent(event) } finally {
            if (event.actionMasked == MotionEvent.ACTION_UP || event.actionMasked == MotionEvent.ACTION_CANCEL)
                listener?.onAction(ImeKeyAction.CandidateTouch(false))
        }
    }

    private val clipboardBar: LinearLayout
    private val clipboardOpen: ImageView
    private val clipboardPreview: TextView
    private val compositionView: TextView
    private val plusButton: ImageView
    private val candidateRow: LinearLayout
    private val candidateStrip: LinearLayout
    private val voiceBar: LinearLayout
    private val voiceText: TextView
    private val voiceConfirm: TextView
    private val voiceCancel: TextView
    private val candidateScroll: HorizontalScrollView
    private val hideButton: ImageView
    private val candidateDivider: FrameLayout
    private val toolbarSpacer: View
    private val symbolToolbar: LinearLayout
    private val symbolClose: TextView
    private val board: PercentBoard
    private val stack: FrameLayout
    private val segmentScroll: ScrollView
    private val segmentList: LinearLayout
    private val overlay: FrameLayout
    private val overlayHost: LinearLayout
    private val voiceOverlay: LinearLayout
    private val voiceOverlayText: TextView
    private val handler = Handler(Looper.getMainLooper())

    private var layout = ImeLayout.Chinese
    private var shiftState = ShiftState.Off
    private var enterLabel = "换行"
    private var composing = false
    private var compositionCursor = -1
    private var segments: List<Pair<String, String>> = emptyList()
    private var selectedSegment: String? = null
    private var symbolCategory = 0
    private var recentSymbols: List<String> = emptyList()
    private var panel = KeyboardPanel.None
    private var hasClipboardHint = false
    private var displayedCandidates: List<String> = emptyList()
    private var candidateGroupKey = ""
    private var displayedKnowledgeNames: Set<String> = emptySet()
    private var expandedLeftScroll: ScrollView? = null
    private var expandedRightScroll: ListView? = null
    private var expandedRightLines: ListView? = null
    private var renderedExpandedWidth = 0
    private val expandedWordWidths = LruCache<String, Float>(512)
    private var expandedTextSize = 0f
    private var renderedExpandedRowHeight = 0
    private var renderedExpandedSegments: List<Pair<String, String>> = emptyList()
    private var renderedExpandedSelectedSegment: String? = null
    private var renderedExpandedCandidates: List<String> = emptyList()
    private var renderedCandidateGroupKey = ""
    private val knowledgeStack = ArrayList<KnowledgeParser.Entry>()

    init {
        orientation = VERTICAL
        clipChildren = false
        clipToPadding = false
        setBackgroundColor(KeyboardSpec.COLOR_ROOT)
        isMotionEventSplittingEnabled = true
        val keyLeft = keyboardLeftInset()
        clipboardBar = LinearLayout(context).apply {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            visibility = GONE
            setPadding(keyLeft, dp(4), keyboardRightInset(), dp(4))
        }
        clipboardPreview = TextView(context).apply {
            setTextColor(KeyboardSpec.COLOR_TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f)
            maxLines = 1
            ellipsize = TextUtils.TruncateAt.END
            layoutParams = LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f)
            setOnClickListener { (clipboardPreview.tag as? String)?.let { listener?.onAction(ImeKeyAction.CommitClipboard(it)) } }
        }
        clipboardOpen = toolbarButton(R.drawable.ime_clipboard_gray, "粘贴剪贴板内容") {
            (clipboardPreview.tag as? String)?.let { listener?.onAction(ImeKeyAction.CommitClipboard(it)) }
        }
        clipboardBar.addView(clipboardOpen, toolbarButtonParams().apply { rightMargin = dp(8) })
        clipboardBar.addView(clipboardPreview)
        clipboardBar.addView(View(context).apply { setBackgroundColor(0xFFBCC0C4.toInt()) }, LayoutParams(dp(1), dp(18)).apply { setMargins(dp(8), 0, dp(10), 0) })
        clipboardBar.addView(toolbarButton(R.drawable.ime_toolbar_close, "关闭剪贴板提示") {
            listener?.onAction(ImeKeyAction.ClipboardDismiss)
        }, toolbarButtonParams())
        addView(clipboardBar, LayoutParams(LayoutParams.MATCH_PARENT,
            dp(KeyboardSpec.COMPOSITION_H_DP + KeyboardSpec.CANDIDATE_H_DP + KeyboardSpec.TOOLBAR_SPACER_DP)))

        candidateStrip = LinearLayout(context).apply {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(KeyboardSpec.CANDIDATE_H_DP)
            clipChildren = false
            clipToPadding = false
            setPadding(0, 0, keyboardRightInset(), 0)
        }
        plusButton = toolbarButton(R.drawable.ime_toolbar_plus, "打开收藏") {
            listener?.onAction(ImeKeyAction.Favorites)
        }
        compositionView = object : TextView(context) {
            override fun onDraw(canvas: Canvas) {
                super.onDraw(canvas)
                val textLayout = layout ?: return
                if (compositionCursor < 0 || compositionCursor > text.length) return
                val line = textLayout.getLineForOffset(compositionCursor)
                val x = totalPaddingLeft + textLayout.getPrimaryHorizontal(compositionCursor)
                val top = totalPaddingTop + (height - totalPaddingTop - totalPaddingBottom - textLayout.height) / 2f
                val caretPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = KeyboardSpec.COLOR_TEXT; strokeWidth = dp(1).toFloat() }
                canvas.drawLine(x, top + textLayout.getLineTop(line), x, top + textLayout.getLineBottom(line), caretPaint)
            }
        }.apply {
            setTextColor(KeyboardSpec.COLOR_TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            setPadding(keyLeft, 0, dp(8), 0)
            gravity = Gravity.CENTER_VERTICAL
            setOnTouchListener { _, event ->
                if (compositionCursor < 0) false else {
                    if (event.actionMasked == MotionEvent.ACTION_DOWN || event.actionMasked == MotionEvent.ACTION_MOVE || event.actionMasked == MotionEvent.ACTION_UP)
                        listener?.onAction(ImeKeyAction.PreeditCursor(getOffsetForPosition(event.x, event.y)))
                    true
                }
            }
        }
        addView(compositionView, LayoutParams(LayoutParams.MATCH_PARENT, dp(KeyboardSpec.COMPOSITION_H_DP)))
        candidateScroll = HorizontalScrollView(context).apply {
            isHorizontalScrollBarEnabled = false
            clipChildren = true
            clipToPadding = true
        }
        candidateRow = LinearLayout(context).apply {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(keyLeft, 0, 0, 0)
        }
        candidateScroll.addView(candidateRow, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.MATCH_PARENT))
        hideButton = toolbarButton(R.drawable.ime_toolbar_collapse, "收起键盘") {
                listener?.onAction(when {
                    panel == KeyboardPanel.Candidates -> ImeKeyAction.HidePanel
                    composing -> ImeKeyAction.ExpandCandidates
                    else -> ImeKeyAction.Hide
                })
        }
        candidateDivider = FrameLayout(context).apply {
            setBackgroundColor(KeyboardSpec.COLOR_ROOT)
            addView(View(context).apply { setBackgroundColor(0xFFD1D5D9.toInt()) },
                FrameLayout.LayoutParams(dp(1), dp(22), Gravity.CENTER))
        }
        symbolToolbar = LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, dp(12), 0, 0)
            visibility = GONE
        }
        listOf("(", ")", "、", "。", "：", "@", "；", "半").forEach { mark ->
            symbolToolbar.addView(TextView(context).apply {
                text = mark
                gravity = Gravity.CENTER
                setTextColor(KeyboardSpec.COLOR_TEXT)
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f)
                setOnClickListener { listener?.onAction(ImeKeyAction.Text(mark)) }
            }, LayoutParams(0, LayoutParams.MATCH_PARENT, 1f))
        }
        symbolClose = TextView(context).apply {
            text = "×"
            gravity = Gravity.CENTER
            setTextColor(0xFF777A80.toInt())
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 26f)
            visibility = GONE
            setOnClickListener { listener?.onAction(ImeKeyAction.Switch(ImeLayout.Chinese)) }
        }
        candidateStrip.addView(plusButton, toolbarButtonParams().apply { setMargins(keyLeft, 0, dp(6), 0) })
        candidateStrip.addView(candidateScroll,
            LinearLayout.LayoutParams(0, dp(KeyboardSpec.CANDIDATE_H_DP), 1f))
        candidateStrip.addView(candidateDivider, LayoutParams(dp(9), LayoutParams.MATCH_PARENT))
        candidateStrip.addView(FrameLayout(context).apply {
            clipChildren = false
            clipToPadding = false
            setBackgroundColor(KeyboardSpec.COLOR_ROOT)
            addView(hideButton, FrameLayout.LayoutParams(dp(KeyboardSpec.TOOLBAR_BUTTON_DP), dp(KeyboardSpec.TOOLBAR_BUTTON_DP), Gravity.CENTER))
        }, LayoutParams(dp(KeyboardSpec.TOOLBAR_BUTTON_DP), LayoutParams.MATCH_PARENT))
        candidateStrip.addView(symbolToolbar, LayoutParams(0, LayoutParams.MATCH_PARENT, 1f))
        candidateStrip.addView(symbolClose, LayoutParams(dp(40), LayoutParams.MATCH_PARENT))
        addView(candidateStrip, LayoutParams(LayoutParams.MATCH_PARENT, dp(KeyboardSpec.CANDIDATE_H_DP)))
        voiceBar = LinearLayout(context).apply {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(12), 0, dp(12), 0)
            setBackgroundColor(KeyboardSpec.COLOR_ROOT)
            visibility = GONE
        }
        voiceText = TextView(context).apply {
            setTextColor(KeyboardSpec.COLOR_TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
            maxLines = 2
            ellipsize = TextUtils.TruncateAt.END
            gravity = Gravity.CENTER_VERTICAL
        }
        voiceConfirm = chip("上屏") { listener?.onAction(ImeKeyAction.VoiceConfirm) }
        voiceCancel = chip("取消") { listener?.onAction(ImeKeyAction.VoiceDismiss) }
        voiceBar.addView(voiceText, LayoutParams(0, LayoutParams.MATCH_PARENT, 1f))
        voiceBar.addView(voiceConfirm)
        voiceBar.addView(voiceCancel)
        addView(voiceBar, LayoutParams(LayoutParams.MATCH_PARENT,
            dp(KeyboardSpec.COMPOSITION_H_DP + KeyboardSpec.CANDIDATE_H_DP)))
        toolbarSpacer = View(context)
        addView(toolbarSpacer, LayoutParams(LayoutParams.MATCH_PARENT, dp(KeyboardSpec.TOOLBAR_SPACER_DP)))

        stack = FrameLayout(context)
        board = PercentBoard(context) { action -> listener?.onAction(action) }
        segmentList = LinearLayout(context).apply { orientation = VERTICAL }
        segmentScroll = ScrollView(context).apply {
            visibility = GONE
            isVerticalScrollBarEnabled = false
            overScrollMode = View.OVER_SCROLL_NEVER
            background = GradientDrawable().apply {
                cornerRadius = dp(KeyboardSpec.CORNER_DP).toFloat()
                setColor(KeyboardSpec.COLOR_FUNC)
            }
            clipToOutline = true
            addView(segmentList)
        }
        overlay = FrameLayout(context).apply {
            visibility = GONE
            setBackgroundColor(0x66000000)
            setOnClickListener { listener?.onAction(ImeKeyAction.HidePanel) }
        }
        overlayHost = LinearLayout(context).apply {
            orientation = VERTICAL
            setBackgroundColor(KeyboardSpec.COLOR_ROOT)
            setOnClickListener { }
        }
        overlay.addView(
            overlayHost,
            FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT),
        )
        stack.addView(board, FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
        stack.addView(segmentScroll)
        stack.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> updateSegmentScrollGeometry() }
        stack.addView(overlay, FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
        voiceOverlayText = TextView(context).apply {
            setTextColor(KeyboardSpec.COLOR_TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 20f)
            gravity = Gravity.CENTER
            setPadding(dp(24), 0, dp(24), 0)
        }
        voiceOverlay = LinearLayout(context).apply {
            gravity = Gravity.CENTER
            setBackgroundColor(KeyboardSpec.COLOR_ROOT)
            visibility = GONE
            addView(voiceOverlayText, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
        }
        stack.addView(voiceOverlay, FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
        addView(stack, LayoutParams(LayoutParams.MATCH_PARENT, boardHeight(KeyboardSpec.KEY_HEIGHT_DP)))
        rebuildBoard()
    }

    fun setLayout(value: ImeLayout, shift: ShiftState, enterLabel: String) {
        if (layout == value && shiftState == shift && this.enterLabel == enterLabel && board.keys.isNotEmpty()) return
        layout = value
        shiftState = shift
        this.enterLabel = enterLabel
        rebuildBoard()
    }

    fun setComposition(text: String, hasInput: Boolean = text.isNotEmpty()) {
        if (!hasInput && panel == KeyboardPanel.Candidates) hidePanel()
        val inputStateChanged = composing != hasInput
        composing = hasInput
        candidateStrip.clipChildren = hasInput
        candidateStrip.clipToPadding = hasInput
        if (compositionView.text.toString() != text) compositionView.text = text
        plusButton.visibility = if (showPlus()) VISIBLE else GONE
        plusButton.translationY = if (hasInput) 0f else -dp(8).toFloat()
        hideButton.translationY = if (hasInput) 0f else -dp(8).toFloat()
        // The divider is centered in 9dp; center the arrow between that line and the key edge.
        hideButton.translationX = if (hasInput) -dp(9) / 4f else 0f
        hideButton.rotation = if (panel == KeyboardPanel.Candidates) 180f else 0f
        val iconPadding = dp(KeyboardSpec.TOOLBAR_ICON_PADDING_DP)
        hideButton.setPadding(iconPadding, iconPadding, iconPadding, iconPadding)
        val hideParent = hideButton.parent as View
        val hideWidth = dp(if (hasInput) 37 else KeyboardSpec.TOOLBAR_BUTTON_DP)
        if (hideParent.layoutParams.width != hideWidth)
            hideParent.layoutParams = hideParent.layoutParams.apply { width = hideWidth }
        if (inputStateChanged) hideButton.background = if (hasInput) null else GradientDrawable().apply {
            shape = GradientDrawable.OVAL
            setColor(KeyboardSpec.COLOR_WHITE)
        }
        hideButton.setColorFilter(0xFF777A80.toInt())
        candidateDivider.visibility = if (hasInput) VISIBLE else GONE
        hideButton.contentDescription = if (panel == KeyboardPanel.Candidates) "收起候选"
            else if (hasInput) "展开更多候选" else "收起键盘"
    }
    fun setCompositionCursor(position: Int) {
        compositionCursor = position.coerceAtMost(compositionView.text.length)
        compositionView.invalidate()
    }

    fun showVoiceListening(partial: String) {
        voiceText.text = if (partial.isBlank()) "正在听，请按住说话" else partial
        voiceOverlayText.text = if (partial.isBlank()) "正在听…" else partial
        voiceConfirm.visibility = GONE
        voiceCancel.visibility = GONE
        voiceBar.visibility = VISIBLE
        voiceOverlay.visibility = VISIBLE
        updatePanelSpace()
    }

    fun showVoiceProcessing(partial: String) {
        voiceText.text = if (partial.isBlank()) "正在识别…" else "正在识别：$partial"
        voiceConfirm.visibility = GONE
        voiceCancel.visibility = VISIBLE
        voiceBar.visibility = VISIBLE
        voiceOverlay.visibility = GONE
        updatePanelSpace()
    }

    fun showVoiceReview(text: String, message: String? = null) {
        voiceText.text = message ?: text
        voiceConfirm.visibility = if (text.isBlank()) GONE else VISIBLE
        voiceCancel.visibility = VISIBLE
        voiceBar.visibility = VISIBLE
        voiceOverlay.visibility = GONE
        updatePanelSpace()
    }

    fun hideVoice() {
        voiceOverlay.visibility = GONE
        voiceBar.visibility = GONE
        updatePanelSpace()
    }

    fun setCandidates(words: List<String>, knowledgeNames: Set<String> = emptySet(), groupKey: String = "") {
        val newGroup = candidateGroupKey != groupKey
        candidateGroupKey = groupKey
        if (newGroup) {
            expandedRightScroll?.setSelection(0)
            candidateScroll.scrollTo(0, 0)
        }
        if (displayedCandidates == words && displayedKnowledgeNames == knowledgeNames) {
            if (newGroup && panel == KeyboardPanel.Candidates) renderExpandedCandidates()
            return
        }
        val stripWords = words.take(16)
        val stripKnowledge = knowledgeNames.intersect(stripWords.toSet())
        val simpleRow = stripKnowledge.isEmpty() && displayedKnowledgeNames.isEmpty() &&
            (0 until candidateRow.childCount).all { candidateRow.getChildAt(it) is TextView }
        displayedCandidates = words
        displayedKnowledgeNames = knowledgeNames
        if (simpleRow) {
            while (candidateRow.childCount > stripWords.size)
                candidateRow.removeViewAt(candidateRow.childCount - 1)
            stripWords.forEachIndexed { index, word ->
                if (index < candidateRow.childCount)
                    updateCandidateLabel(candidateRow.getChildAt(index) as TextView, word, index)
                else candidateRow.addView(candidateLabel(word, index))
            }
            if (panel == KeyboardPanel.Candidates) renderExpandedCandidates()
            return
        }
        candidateRow.removeAllViews()
        val knowledgeWords = stripWords.withIndex().filter { it.value in stripKnowledge }
        if (knowledgeWords.isNotEmpty()) {
            val knowledgeRow = LinearLayout(context).apply {
                orientation = HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
            }
            knowledgeWords.forEach { (index, word) ->
                val expanded = panel == KeyboardPanel.Knowledge && knowledgeStack.firstOrNull()?.name == word
                knowledgeRow.addView(candidateLabel(word, index))
                knowledgeRow.addView(ImageView(context).apply {
                    setImageResource(R.drawable.ime_knowledge_expand)
                    imageTintList = ColorStateList.valueOf(
                        if (expanded) KeyboardSpec.COLOR_HILITE else KeyboardSpec.COLOR_TEXT
                    )
                    rotation = if (expanded) 180f else 0f
                    setPadding(dp(3), dp(3), dp(3), dp(3))
                    background = GradientDrawable().apply {
                        shape = GradientDrawable.OVAL
                        setColor(KeyboardSpec.COLOR_WHITE)
                    }
                    contentDescription = "展开${word}释义"
                    setOnClickListener { listener?.onAction(ImeKeyAction.KnowledgeDetails(word)) }
                }, LayoutParams(dp(28), dp(28)).apply { setMargins(dp(5), 0, dp(8), 0) })
            }
            candidateRow.addView(knowledgeRow)
        }
        stripWords.forEachIndexed { index, word ->
            if (word !in stripKnowledge) candidateRow.addView(candidateLabel(word, index))
        }
        if (panel == KeyboardPanel.Candidates) renderExpandedCandidates()
    }

    private fun candidateLabel(word: String, index: Int): TextView = TextView(context).apply {
        updateCandidateLabel(this, word, index)
    }

    private fun updateCandidateLabel(label: TextView, word: String, index: Int) = label.apply {
        val visibleWord = word.filterNot { Character.isISOControl(it) }.trimEnd {
            it.isWhitespace() || Character.isSpaceChar(it) || Character.getType(it) == Character.FORMAT.toInt()
        }
        if (text.toString() == visibleWord && tag == index) return@apply
        tag = index
        text = visibleWord
        setTextColor(if (index == 0) KeyboardSpec.COLOR_HILITE else KeyboardSpec.COLOR_CANDIDATE)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f)
        setPadding(dp(8), dp(2), dp(8), dp(2))
        gravity = Gravity.CENTER
        setSingleLine(true)
        minWidth = 0
        minimumWidth = 0
        val inkBounds = android.graphics.Rect()
        paint.getTextBounds(visibleWord, 0, visibleWord.length, inkBounds)
        layoutParams = LayoutParams(
            inkBounds.right.coerceAtLeast(1) + paddingLeft + paddingRight + dp(1),
            android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
        )
          if (index == 0 && background == null) background = GradientDrawable().apply {
            cornerRadius = dp(KeyboardSpec.CORNER_DP).toFloat()
            setColor(KeyboardSpec.COLOR_WHITE)
          } else if (index != 0) background = null
        setOnClickListener { listener?.onAction(ImeKeyAction.Candidate(index)) }
    }

    fun visibleCandidateIndicesBefore(index: Int): List<Int> {
        val result = mutableSetOf<Int>()
        fun visit(view: View) {
            if (!view.isShown) return
            val candidate = view.tag as? Int
            if (view is TextView && candidate != null && candidate in 0 until index) {
                val rect = android.graphics.Rect()
                if (view.getGlobalVisibleRect(rect) && rect.width() >= view.width / 2 && rect.height() >= view.height / 2)
                    result.add(candidate)
            }
            if (view is android.view.ViewGroup) for (i in 0 until view.childCount) visit(view.getChildAt(i))
        }
        if (panel == KeyboardPanel.Candidates) expandedRightLines?.let { visit(it) }
        else visit(candidateRow)
        return result.sorted()
    }

    val candidatesExpanded: Boolean get() = panel == KeyboardPanel.Candidates

    fun showExpandedCandidates() {
        if (!composing || displayedCandidates.isEmpty()) return
        panel = KeyboardPanel.Candidates
        if (expandedRightLines?.isAttachedToWindow != true) {
            expandedLeftScroll = null
            expandedRightScroll = null
            expandedRightLines = null
        }
        updatePanelSpace()
        hideButton.rotation = 180f
        hideButton.contentDescription = "收起候选"
        candidateScroll.visibility = INVISIBLE
        overlay.visibility = VISIBLE
        renderExpandedCandidates()
    }

    private fun renderExpandedCandidates() {
        val boardWidth = board.width.takeIf { it > 0 } ?: resources.displayMetrics.widthPixels
        val leftInset = (boardWidth * 0.04f).toInt()
        val candidateStart = (boardWidth * 0.2116f).toInt()
        val contentWidth = boardWidth - leftInset - keyboardRightInset()
        val leftWidth = candidateStart - leftInset
        val rightWidth = contentWidth - leftWidth
        val rowHeight = (boardHeight(board.keyHeightDp) - dp(18)) / 5
        if (expandedLeftScroll != null && expandedRightLines != null &&
            segments == renderedExpandedSegments && selectedSegment == renderedExpandedSelectedSegment
        ) {
            if (displayedCandidates != renderedExpandedCandidates ||
                rightWidth != renderedExpandedWidth || rowHeight != renderedExpandedRowHeight) {
                renderCandidateLines(expandedRightLines!!, rightWidth, rowHeight)
                renderedExpandedCandidates = displayedCandidates.toList()
            }
            if (candidateGroupKey != renderedCandidateGroupKey) {
                renderedCandidateGroupKey = candidateGroupKey
                val scroll = expandedRightScroll
                scroll?.post { scroll.setSelection(0) }
            }
            return
        }
        val leftY = if (segments == renderedExpandedSegments) expandedLeftScroll?.scrollY ?: 0 else 0
        val rightY = if (displayedCandidates == renderedExpandedCandidates &&
            candidateGroupKey == renderedCandidateGroupKey) expandedRightScroll?.firstVisiblePosition ?: 0 else 0
        overlayHost.removeAllViews()
        overlayHost.setPadding(leftInset, 0, keyboardRightInset(), dp(18))
        overlayHost.setBackgroundColor(0xFFE0E3E6.toInt())
        val left = LinearLayout(context).apply {
            orientation = VERTICAL
            setBackgroundColor(0xFFC8CDD3.toInt())
        }
        segments.forEach { (label, replacement) ->
            left.addView(TextView(context).apply {
                text = label
                gravity = Gravity.CENTER
                setTextColor(0xFF171A1C.toInt())
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
                maxLines = 1
                background = segmentBackground(replacement == selectedSegment)
                setOnClickListener { listener?.onAction(ImeKeyAction.Segment(replacement)) }
            }, LayoutParams(LayoutParams.MATCH_PARENT, rowHeight))
        }
        val lines = ExpandedCandidateList(context).apply { isVerticalScrollBarEnabled = false; dividerHeight = 1 }
        renderCandidateLines(lines, rightWidth, rowHeight)
        val right = FrameLayout(context)
        val rightScroll = lines
        right.addView(rightScroll, FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
        right.addView(FrameLayout(context).apply {
            setBackgroundColor(KeyboardSpec.COLOR_FUNC)
            addView(ImageView(context).apply {
                setImageResource(R.drawable.ime_backspace)
                scaleType = ImageView.ScaleType.FIT_CENTER
            }, FrameLayout.LayoutParams(
                dp((KeyboardSpec.BACKSPACE_ICON_HEIGHT_DP * KeyboardSpec.BACKSPACE_ICON_RATIO).toInt()),
                dp(KeyboardSpec.BACKSPACE_ICON_HEIGHT_DP.toInt()), Gravity.CENTER))
            contentDescription = "退格"
            setOnClickListener { listener?.onAction(ImeKeyAction.Backspace) }
        }, FrameLayout.LayoutParams(rightWidth / 5, dp(42), Gravity.END or Gravity.BOTTOM))
        val leftScroll = ScrollView(context).apply {
            isVerticalScrollBarEnabled = false
            addView(left)
        }
        overlayHost.addView(LinearLayout(context).apply {
            orientation = HORIZONTAL
            addView(leftScroll, LayoutParams(leftWidth, LayoutParams.MATCH_PARENT))
            addView(right, LayoutParams(0, LayoutParams.MATCH_PARENT, 1f))
        }, LayoutParams(LayoutParams.MATCH_PARENT, 0, 1f))
        expandedLeftScroll = leftScroll
        expandedRightScroll = rightScroll
        expandedRightLines = lines
        renderedExpandedSegments = segments.toList()
        renderedExpandedSelectedSegment = selectedSegment
        renderedExpandedCandidates = displayedCandidates.toList()
        renderedCandidateGroupKey = candidateGroupKey
        if (leftY > 0) leftScroll.post { leftScroll.scrollTo(0, leftY) }
        if (rightY > 0) rightScroll.post { rightScroll.setSelection(rightY) }
    }

    private class ExpandedCandidateList(context: Context) : ListView(context) {
        private val slop = ViewConfiguration.get(context).scaledTouchSlop
        private var downX = 0f
        private var downY = 0f
        private var pressedLabel: TextView? = null

        private fun candidateAt(x: Float, y: Float): TextView? {
            val position = pointToPosition(x.toInt(), y.toInt())
            val row = getChildAt(position - firstVisiblePosition) as? LinearLayout ?: return null
            val rowX = x - row.left
            val rowY = y - row.top
            for (column in 0 until row.childCount) {
                val label = row.getChildAt(column) as? TextView ?: continue
                if (rowX >= label.left && rowX < label.right && rowY >= label.top && rowY < label.bottom) {
                    return label
                }
            }
            return null
        }

        override fun dispatchTouchEvent(event: MotionEvent): Boolean {
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    downX = event.x
                    downY = event.y
                    pressedLabel = candidateAt(event.x, event.y)
                }
                MotionEvent.ACTION_MOVE -> if (moved(event)) pressedLabel = null
                MotionEvent.ACTION_POINTER_DOWN, MotionEvent.ACTION_CANCEL -> pressedLabel = null
                MotionEvent.ACTION_UP -> {
                    val label = pressedLabel
                    pressedLabel = null
                    if (label != null && !moved(event) && label === candidateAt(event.x, event.y)) {
                        // Cancel ListView's gesture before committing the exact visible cell.
                        val cancel = MotionEvent.obtain(event)
                        cancel.action = MotionEvent.ACTION_CANCEL
                        try {
                            super.dispatchTouchEvent(cancel)
                        } finally {
                            cancel.recycle()
                        }
                        label.performClick()
                        return true
                    }
                }
            }
            return super.dispatchTouchEvent(event)
        }

        private fun moved(event: MotionEvent) =
            kotlin.math.abs(event.x - downX) > slop || kotlin.math.abs(event.y - downY) > slop
    }

    private fun renderCandidateLines(lines: ListView, rightWidth: Int, rowHeight: Int) {
        renderedExpandedWidth = rightWidth
        renderedExpandedRowHeight = rowHeight
        val words = displayedCandidates.map { it.replace('\n', ' ') }
        val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            textSize = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 18f, resources.displayMetrics)
        }
        if (expandedTextSize != textPaint.textSize) {
            expandedWordWidths.evictAll()
            expandedTextSize = textPaint.textSize
        }
        val padding = dp(20)
        val measured = words.map { word ->
            val textWidth = expandedWordWidths.get(word)
                ?: textPaint.measureText(word).also { expandedWordWidths.put(word, it) }
            textWidth + padding
        }
        val widths = measured.map { it.toInt().coerceIn(rightWidth / 5, rightWidth) }
        val rows = mutableListOf<List<Int>>()
        var row = mutableListOf<Int>()
        var used = 0
        widths.forEachIndexed { index, width ->
            if (used > 0 && used + width > rightWidth) {
                rows.add(row)
                row = mutableListOf()
                used = 0
            }
            row.add(index)
            used += width
        }
        if (row.isNotEmpty()) rows.add(row)
        val restoreScroll = lines.adapter != null
        val first = lines.firstVisiblePosition
        val top = lines.getChildAt(0)?.top ?: 0
        lines.adapter = object : BaseAdapter() {
            override fun getCount() = rows.size + 1
            override fun getItem(position: Int): Any = rows.getOrNull(position) ?: emptyList<Int>()
            override fun getItemId(position: Int) = position.toLong()
            override fun getViewTypeCount() = 2
            override fun getItemViewType(position: Int) = if (position == rows.size) 1 else 0
            override fun areAllItemsEnabled() = false
            override fun isEnabled(position: Int) = position in rows.indices
            override fun getView(position: Int, convertView: View?, parent: ViewGroup): View {
                if (position == rows.size) return (convertView ?: View(context)).apply {
                    layoutParams = android.widget.AbsListView.LayoutParams(LayoutParams.MATCH_PARENT, dp(42))
                }
                val container = convertView as? LinearLayout ?: LinearLayout(context).apply {
                    gravity = Gravity.CENTER_VERTICAL
                }
                container.layoutParams = android.widget.AbsListView.LayoutParams(LayoutParams.MATCH_PARENT, rowHeight)
                val indices = rows[position]
                while (container.childCount > indices.size) container.removeViewAt(container.childCount - 1)
                val remaining = rightWidth - indices.sumOf { widths[it] }
                indices.forEachIndexed { column, index ->
                    val label = container.getChildAt(column) as? TextView
                        ?: TextView(context).also { container.addView(it) }
                    label.apply {
                        tag = index
                        text = words[index]
                        setTextColor(0xFF171A1C.toInt())
                        setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f)
                        setSingleLine(false)
                        maxLines = if (measured[index] > rightWidth) 2 else 1
                        includeFontPadding = false
                        gravity = Gravity.CENTER
                        setPadding(dp(10), dp(4), dp(10), dp(4))
                        layoutParams = LayoutParams(
                            widths[index] + remaining / indices.size + if (column < remaining % indices.size) 1 else 0,
                            rowHeight,
                        )
                        setOnClickListener { listener?.onAction(ImeKeyAction.Candidate(index)) }
                    }
                }
                return container
            }
        }
        if (restoreScroll) lines.setSelectionFromTop(first.coerceAtMost(rows.size), top)
    }

    fun showKnowledge(entry: KnowledgeParser.Entry) {
        if (panel != KeyboardPanel.Knowledge) knowledgeStack.clear()
        knowledgeStack.add(entry)
        renderKnowledgeCard(entry)
    }

    fun toggleKnowledge(entry: KnowledgeParser.Entry) {
        if (panel == KeyboardPanel.Knowledge && knowledgeStack.firstOrNull()?.name == entry.name) hidePanel()
        else showKnowledge(entry)
    }

    private fun renderKnowledgeCard(entry: KnowledgeParser.Entry) {
        panel = KeyboardPanel.Knowledge
        updatePanelSpace()
        overlay.visibility = VISIBLE
        overlayHost.removeAllViews()
        overlayHost.setBackgroundColor(0xFFE0E3E6.toInt())
        overlayHost.setPadding(dp(14), dp(12), dp(14), dp(20))
        val body = FrameLayout(context)
        val content = LinearLayout(context).apply {
            orientation = VERTICAL
            gravity = if (entry.children.isEmpty()) Gravity.CENTER_VERTICAL else Gravity.TOP
            setPadding(dp(16), dp(12), dp(16), dp(12))
        }
        if (entry.definition.isNotBlank()) content.addView(knowledgeParagraph(entry.definition).apply {
            if (entry.children.isEmpty()) {
                gravity = Gravity.CENTER_VERTICAL
                setPadding(0, 0, 0, 0)
            }
            contentDescription = "插入${entry.name}定义"
            setOnClickListener { listener?.onAction(ImeKeyAction.KnowledgeText(entry.definition)) }
        })
        if (entry.name == "心法" && entry.children.isNotEmpty()) {
            val names = entry.children.joinToString("、") { it.name }
            content.addView(knowledgeParagraph(names).apply {
                setOnClickListener { listener?.onAction(ImeKeyAction.KnowledgeText(names)) }
            })
        } else {
            entry.children.forEach { child ->
                val expandable = child.definition.isNotBlank() || child.children.isNotEmpty()
                content.addView(TextView(context).apply {
                    text = child.name + if (expandable) "  ⌄" else ""
                    setTextColor(KeyboardSpec.COLOR_TEXT)
                    setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
                    gravity = Gravity.CENTER_VERTICAL
                    minHeight = dp(44)
                    setOnClickListener {
                        if (expandable) showKnowledge(child)
                        else listener?.onAction(ImeKeyAction.KnowledgeText(child.name))
                    }
                })
            }
            if (entry.children.isNotEmpty()) content.addView(chip("插入全部") {
                listener?.onAction(ImeKeyAction.KnowledgeText(entry.children.joinToString("、") { it.name }))
            })
        }
        val card = ScrollView(context).apply {
            isFillViewport = true
            isVerticalScrollBarEnabled = false
            background = GradientDrawable().apply {
                cornerRadius = dp(20).toFloat()
                setColor(0xFFFAFAFA.toInt())
            }
            addView(content)
        }
        body.addView(card, FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, dp(80), Gravity.TOP))
        overlayHost.addView(body, LayoutParams(LayoutParams.MATCH_PARENT, 0, 1f))
    }

    private fun knowledgeParagraph(text: String): TextView = TextView(context).apply {
        this.text = text
        setTextColor(KeyboardSpec.COLOR_TEXT)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
        setLineSpacing(dp(6).toFloat(), 1f)
        setPadding(0, dp(16), 0, dp(16))
    }

    fun setSegments(labels: List<Pair<String, String>>, selectedReplacement: String? = null) {
        if (segments == labels && selectedSegment == selectedReplacement) return
        segments = labels
        selectedSegment = selectedReplacement
        if (layout == ImeLayout.Chinese) rebuildBoard()
        if (panel == KeyboardPanel.Candidates) renderExpandedCandidates()
    }

    private fun updateSegmentScrollGeometry() {
        if (stack.width == 0) return
        val width = (stack.width * 0.1556f).toInt()
        val height = 3 * dp(board.keyHeightDp) + 2 * dp(KeyboardSpec.VERTICAL_GAP_DP)
        val left = (stack.width * 0.04f).toInt()
        val params = segmentScroll.layoutParams as FrameLayout.LayoutParams
        if (params.width != width || params.height != height || params.leftMargin != left) {
            segmentScroll.layoutParams = params.apply {
                this.width = width
                this.height = height
                leftMargin = left
            }
        }
    }

    private fun renderSegmentScroll() {
        val scrollable = layout == ImeLayout.Chinese && segments.size > 4
        segmentScroll.visibility = if (scrollable) VISIBLE else GONE
        if (!scrollable) return
        val height = 3 * dp(board.keyHeightDp) + 2 * dp(KeyboardSpec.VERTICAL_GAP_DP)
        val rowHeight = height / 4
        while (segmentList.childCount > segments.size)
            segmentList.removeViewAt(segmentList.childCount - 1)
        segments.forEachIndexed { index, (label, replacement) ->
            val row = if (index < segmentList.childCount)
                segmentList.getChildAt(index) as TextView
            else TextView(context).apply {
                gravity = Gravity.CENTER
                setTextColor(KeyboardSpec.COLOR_TEXT)
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
                segmentList.addView(this, LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, rowHeight))
            }
            if (row.text.toString() != label) row.text = label
            row.background = segmentBackground(replacement == selectedSegment)
            row.setOnClickListener { listener?.onAction(ImeKeyAction.Segment(replacement)) }
            if (row.layoutParams.height != rowHeight)
                row.layoutParams = row.layoutParams.apply { this.height = rowHeight }
        }
        segmentScroll.scrollTo(0, 0)
        updateSegmentScrollGeometry()
    }

    fun setClipboardHint(text: String?) {
        if (text.isNullOrBlank() && !hasClipboardHint && clipboardBar.visibility == GONE) return
        if (!text.isNullOrBlank() && hasClipboardHint && clipboardPreview.tag == text) return
        hasClipboardHint = !text.isNullOrBlank()
        if (text.isNullOrBlank()) {
            clipboardBar.visibility = GONE
            updatePanelSpace()
            return
        }
        clipboardPreview.tag = text
        clipboardPreview.text = text.replace('\n', ' ')
        updatePanelSpace()
    }

    fun showFavorites(
        categories: List<ZhuFavoritesClient.Category>,
        items: List<ZhuFavoritesClient.Item>,
        selectedCategory: String,
        extraPhrases: List<String>,
    ) {
        panel = KeyboardPanel.Favorites
        plusButton.visibility = GONE
        updatePanelSpace()
        overlay.visibility = VISIBLE
        overlayHost.removeAllViews()
        val top = LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, dp(10), 0, 0)
        }
        top.addView(ImageView(context).apply {
            setImageResource(R.drawable.ime_toolbar_close)
            setPadding(dp(5), dp(5), dp(5), dp(5))
            scaleType = ImageView.ScaleType.FIT_CENTER
            background = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(KeyboardSpec.COLOR_WHITE) }
            contentDescription = "关闭收藏"
            setOnClickListener { listener?.onAction(ImeKeyAction.HidePanel) }
        }, LayoutParams(dp(30), dp(30)).apply { setMargins(dp(19), 0, dp(50), 0) })
        val tabs = LinearLayout(context).apply {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        categories.forEach { category ->
            tabs.addView(TextView(context).apply {
                text = category.name
                setTextColor(if (category.id == selectedCategory) KeyboardSpec.COLOR_HILITE else 0xFF777A80.toInt())
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
                setPadding(dp(10), dp(8), dp(10), dp(8))
                setOnClickListener { listener?.onAction(ImeKeyAction.FavoriteCategory(category.id)) }
            })
        }
        top.addView(HorizontalScrollView(context).apply {
            isHorizontalScrollBarEnabled = false
            addView(tabs)
        }, LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f))
        overlayHost.addView(top, LayoutParams(LayoutParams.MATCH_PARENT, dp(60)))
        val list = LinearLayout(context).apply { orientation = VERTICAL }
        val visible = items.filter { selectedCategory.isEmpty() || it.categoryId == selectedCategory }
        extraPhrases.forEach { phrase ->
            if (selectedCategory.isEmpty()) list.addView(favoriteRow(phrase, null, phrase))
        }
        var nextIndex = 0
        lateinit var more: TextView
        fun addPage() {
            list.removeView(more)
            visible.drop(nextIndex).take(100).forEach { item ->
                if (item.kind == "file" && item.uri != null) {
                    val file = ImeKeyAction.FavoriteFile(item.uri, item.mime, item.title)
                    list.addView(favoriteRow(item.title.ifBlank { "文件" }, "▣", item.title) {
                        listener?.onAction(file)
                    })
                } else {
                    val text = item.text.ifBlank { item.title }
                    list.addView(favoriteRow(text, null, text) {
                        listener?.onAction(ImeKeyAction.FavoriteText(text))
                    })
                }
            }
            nextIndex = (nextIndex + 100).coerceAtMost(visible.size)
            if (nextIndex < visible.size) list.addView(more)
        }
        more = chip("加载更多") { addPage() }.apply { gravity = Gravity.CENTER }
        addPage()
        overlayHost.addView(ScrollView(context).apply { addView(list) }, LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1f))
        overlayHost.addView(chip("导入旧输入法备份") { listener?.onAction(ImeKeyAction.OpenBackup) }.apply {
            gravity = Gravity.CENTER
            setPadding(dp(12), dp(10), dp(12), dp(14))
        })
    }

    fun showClipboard(entries: List<String>) {
        panel = KeyboardPanel.Clipboard
        plusButton.visibility = GONE
        updatePanelSpace()
        overlay.visibility = VISIBLE
        overlayHost.removeAllViews()
        overlayHost.setBackgroundColor(0xFFE0E3E6.toInt())
        overlayHost.setPadding(keyboardLeftInset(), dp(16), keyboardRightInset(), dp(12))
        clipboardOpen.setImageResource(R.drawable.ime_clipboard_green)
        val text = clipboardPreview.tag as? String ?: entries.firstOrNull().orEmpty()
        val card = TextView(context).apply {
            this.text = text
            setTextColor(KeyboardSpec.COLOR_TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 17f)
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(18), dp(12), dp(18), dp(12))
            background = GradientDrawable().apply {
                cornerRadius = dp(12).toFloat()
                setColor(0xFFFCFCFC.toInt())
            }
            setOnClickListener { listener?.onAction(ImeKeyAction.CommitClipboard(text)) }
        }
        overlayHost.addView(card, LayoutParams(LayoutParams.MATCH_PARENT, dp(100)))
        overlayHost.addView(chip("加入收藏") {
            listener?.onAction(ImeKeyAction.AddClipboardFavorite(text))
        }.apply {
            gravity = Gravity.CENTER
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            setPadding(0, dp(10), 0, dp(10))
        }, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT))
    }

    fun hidePanel() {
        panel = KeyboardPanel.None
        knowledgeStack.clear()
        clipboardOpen.setImageResource(R.drawable.ime_clipboard_gray)
        overlayHost.setBackgroundColor(KeyboardSpec.COLOR_ROOT)
        overlayHost.setPadding(0, 0, 0, 0)
        overlay.visibility = GONE
        hideButton.rotation = 0f
        hideButton.contentDescription = if (composing) "展开更多候选" else "收起键盘"
        candidateScroll.visibility = if (layout == ImeLayout.Symbols) GONE else VISIBLE
        updatePanelSpace()
        plusButton.visibility = if (showPlus()) VISIBLE else GONE
    }

    fun setSymbolCategory(value: Int, recent: List<String> = emptyList()) {
        if (symbolCategory == value && recentSymbols == recent) return
        symbolCategory = value
        recentSymbols = recent.toList()
        if (layout == ImeLayout.Symbols) rebuildBoard()
    }

    private fun segmentBackground(selected: Boolean) = StateListDrawable().apply {
        addState(intArrayOf(android.R.attr.state_pressed), ColorDrawable(KeyboardSpec.COLOR_WHITE))
        addState(intArrayOf(), ColorDrawable(if (selected) KeyboardSpec.COLOR_WHITE else 0x00000000))
    }

    private fun rebuildBoard() {
        board.keys = when (layout) {
            ImeLayout.Chinese -> KeyboardSpec.chinese(enterLabel, segments.take(4), selectedSegment)
            ImeLayout.English -> KeyboardSpec.english(shiftState, enterLabel)
            ImeLayout.Number -> KeyboardSpec.number()
            ImeLayout.Symbols -> KeyboardSpec.symbols(symbolCategory, recentSymbols)
        }
        renderSegmentScroll()
        val symbols = layout == ImeLayout.Symbols
        compositionView.visibility = if (symbols) GONE else VISIBLE
        plusButton.visibility = if (showPlus()) VISIBLE else GONE
        candidateScroll.visibility = when {
            symbols -> GONE
            panel == KeyboardPanel.Candidates -> INVISIBLE
            else -> VISIBLE
        }
        hideButton.visibility = if (symbols) GONE else VISIBLE
        symbolToolbar.visibility = if (symbols) VISIBLE else GONE
        symbolClose.visibility = if (symbols) VISIBLE else GONE
        candidateStrip.layoutParams = (candidateStrip.layoutParams as LayoutParams).apply {
            height = dp(if (symbols) KeyboardSpec.CANDIDATE_H_DP + KeyboardSpec.COMPOSITION_H_DP
                else KeyboardSpec.CANDIDATE_H_DP)
        }
        board.shiftState = shiftState
        board.keyHeightDp = if (symbols) KeyboardSpec.SYMBOL_KEY_HEIGHT_DP else KeyboardSpec.KEY_HEIGHT_DP
        stack.layoutParams = (stack.layoutParams as LayoutParams).apply {
            height = boardHeight(board.keyHeightDp)
        }
        updatePanelSpace()
        board.requestLayout()
        board.invalidate()
    }

    private fun headerRow(title: String, onClose: () -> Unit): LinearLayout {
        return LinearLayout(context).apply {
            orientation = HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            addView(TextView(context).apply {
                text = title
                setTextColor(KeyboardSpec.COLOR_TEXT)
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
                setPadding(dp(12), dp(8), dp(12), dp(8))
                layoutParams = LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1f)
            })
            addView(chip("关闭", onClose))
        }
    }

    private fun favoriteRow(
        title: String,
        badge: String?,
        commit: String,
        onClick: (() -> Unit)? = null,
    ): TextView {
        return TextView(context).apply {
            text = if (badge == null) title else "$badge  $title"
            setTextColor(KeyboardSpec.COLOR_TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            maxLines = 2
            ellipsize = TextUtils.TruncateAt.END
            setPadding(dp(12), dp(10), dp(12), dp(10))
            background = rounded(KeyboardSpec.COLOR_WHITE)
            layoutParams = LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT).apply {
                setMargins(dp(12), dp(4), dp(12), dp(4))
            }
            setOnClickListener { (onClick ?: { listener?.onAction(ImeKeyAction.FavoriteText(commit)) }).invoke() }
        }
    }

    private fun rounded(color: Int) = GradientDrawable().apply {
        cornerRadius = dp(12).toFloat()
        setColor(color)
    }

    private fun showPlus() = layout == ImeLayout.Chinese && !composing && panel == KeyboardPanel.None

    private fun updatePanelSpace() {
        val showing = panel != KeyboardPanel.None
        val keepTop = panel == KeyboardPanel.Knowledge || panel == KeyboardPanel.Candidates
        val voiceVisible = voiceBar.visibility == VISIBLE
        val clipboardVisible = hasClipboardHint && !composing && !keepTop && !voiceVisible
        clipboardBar.visibility = if (clipboardVisible) VISIBLE else GONE
        compositionView.visibility = if (voiceVisible || clipboardVisible || (showing && !keepTop) || layout == ImeLayout.Symbols) GONE else VISIBLE
        candidateStrip.visibility = if (voiceVisible || clipboardVisible || (showing && !keepTop)) GONE else VISIBLE
        toolbarSpacer.visibility = if ((showing && !keepTop) || clipboardVisible) GONE else VISIBLE
        val headerHeight = listOf(clipboardBar, compositionView, candidateStrip, voiceBar, toolbarSpacer)
            .filter { it.visibility != GONE }.sumOf { it.layoutParams.height }
        val targetHeight = dp(KeyboardSpec.DEFAULT_HEIGHT_DP) - headerHeight
        if (stack.layoutParams.height != targetHeight) {
            stack.layoutParams = (stack.layoutParams as LayoutParams).apply { height = targetHeight }
        }
    }

    private fun chip(label: String, onClick: () -> Unit): TextView {
        return TextView(context).apply {
            text = label
            setTextColor(KeyboardSpec.COLOR_HILITE)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            setPadding(dp(8), dp(4), dp(8), dp(4))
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

    private fun keyboardLeftInset() =
        (resources.displayMetrics.widthPixels * KeyboardSpec.LEFT_EDGE_FRACTION).toInt()

    private fun keyboardRightInset() = resources.displayMetrics.widthPixels -
        (resources.displayMetrics.widthPixels * KeyboardSpec.RIGHT_EDGE_FRACTION).toInt()

    private fun toolbarButtonParams() =
        LayoutParams(dp(KeyboardSpec.TOOLBAR_BUTTON_DP), dp(KeyboardSpec.TOOLBAR_BUTTON_DP))

    private fun toolbarButton(icon: Int, description: String, action: () -> Unit) = ImageView(context).apply {
        setImageResource(icon)
        val inset = dp(KeyboardSpec.TOOLBAR_ICON_PADDING_DP)
        setPadding(inset, inset, inset, inset)
        scaleType = ImageView.ScaleType.FIT_CENTER
        background = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(KeyboardSpec.COLOR_WHITE) }
        setColorFilter(0xFF777A80.toInt())
        contentDescription = description
        setOnClickListener { action() }
    }

    private fun boardHeight(keyHeightDp: Int): Int = dp(
        if (layout == ImeLayout.Symbols) {
            3 * keyHeightDp + 2 * KeyboardSpec.SYMBOL_ROW_GAP_DP +
                KeyboardSpec.SYMBOL_NAV_GAP_DP + KeyboardSpec.SYMBOL_NAV_HEIGHT_DP +
                KeyboardSpec.SYMBOL_BOTTOM_PAD_DP
        } else {
            4 * keyHeightDp + 3 * KeyboardSpec.VERTICAL_GAP_DP + KeyboardSpec.BOTTOM_PAD_DP
        },
    )

    private inner class PercentBoard(
        context: Context,
        val onKey: (ImeKeyAction) -> Unit,
    ) : ViewGroup(context) {
        private val punctuationPaint = Paint(Paint.ANTI_ALIAS_FLAG)
        var keys: List<KeyboardSpec.Key> = emptyList()
            set(value) {
                if (field == value) return
                val previous = field.mapIndexed { index, key -> key to getChildAt(index) }
                val reused = HashSet<View>()
                val views = value.map { key ->
                    val exact = previous.firstOrNull { it.first == key && it.second !in reused }?.second
                    val matching = exact ?: previous.firstOrNull { (old, view) ->
                        view !in reused && old.kind == KeyboardSpec.Kind.Punctuation &&
                            key.kind == KeyboardSpec.Kind.Punctuation && old.x == key.x &&
                            old.row == key.row && old.w == key.w && old.rows == key.rows &&
                            (view as KeyView).updateKey(key)
                    }?.second
                    (matching ?: KeyView(context, key, onKey, this@ZhuKeyboardView.handler) { shiftState })
                        .also(reused::add)
                }
                field = value
                // Keep unchanged keys attached so an overlapping finger retains its touch target.
                for (index in childCount - 1 downTo 0) {
                    val child = getChildAt(index)
                    if (child !in views) removeView(child)
                }
                views.forEachIndexed { index, child ->
                    if (child.parent == null) addView(child, index)
                    else if (indexOfChild(child) != index) {
                        detachViewFromParent(child)
                        attachViewToParent(child, index, child.layoutParams)
                    }
                }
            }
        var shiftState: ShiftState = ShiftState.Off
        var keyHeightDp: Int = KeyboardSpec.KEY_HEIGHT_DP

        init {
            setWillNotDraw(false)
            isMotionEventSplittingEnabled = true
        }

        override fun onDraw(canvas: Canvas) {
            super.onDraw(canvas)
            if (keys.none { it.kind == KeyboardSpec.Kind.Punctuation }) return
            val widthPx = width.toFloat()
            val keyH = dp(keyHeightDp).toFloat()
            val gap = dp(KeyboardSpec.VERTICAL_GAP_DP).toFloat()
            punctuationPaint.color = KeyboardSpec.COLOR_FUNC
            canvas.drawRoundRect(
                RectF(widthPx * 0.04f, 0f, widthPx * 0.1956f, 3f * keyH + 2f * gap),
                dp(KeyboardSpec.CORNER_DP).toFloat(),
                dp(KeyboardSpec.CORNER_DP).toFloat(),
                punctuationPaint,
            )
        }

        override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
            val width = MeasureSpec.getSize(widthMeasureSpec)
            val keyH = dp(keyHeightDp)
            val symbols = keys.any { it.kind == KeyboardSpec.Kind.Symbol }
            val gap = dp(if (symbols) KeyboardSpec.SYMBOL_ROW_GAP_DP else KeyboardSpec.VERTICAL_GAP_DP)
            val height = boardHeight(keyHeightDp)
            setMeasuredDimension(width, height)
            for (index in 0 until childCount) {
                val child = getChildAt(index)
                val spec = keys[index]
                val childW = (width * spec.w / 100f).toInt().coerceAtLeast(1)
                val childH = if (spec.kind == KeyboardSpec.Kind.SymbolNav) dp(KeyboardSpec.SYMBOL_NAV_HEIGHT_DP)
                    else (spec.rows * keyH + (spec.rows - 1) * gap).toInt().coerceAtLeast(1)
                child.measure(
                    MeasureSpec.makeMeasureSpec(childW, MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(childH, MeasureSpec.EXACTLY),
                )
            }
        }

        override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
            val width = r - l
            val keyH = dp(keyHeightDp)
            val symbols = keys.any { it.kind == KeyboardSpec.Kind.Symbol }
            val gap = dp(if (symbols) KeyboardSpec.SYMBOL_ROW_GAP_DP else KeyboardSpec.VERTICAL_GAP_DP)
            for (index in 0 until childCount) {
                val spec = keys[index]
                val x = (width * spec.x / 100f).toInt()
                val y = if (spec.kind == KeyboardSpec.Kind.SymbolNav) {
                    3 * keyH + 2 * gap + dp(KeyboardSpec.SYMBOL_NAV_GAP_DP)
                } else (spec.row * (keyH + gap)).toInt()
                val child = getChildAt(index)
                child.layout(x, y, x + child.measuredWidth, y + child.measuredHeight)
            }
        }
    }

    private class KeyView(
        context: Context,
        private var spec: KeyboardSpec.Key,
        private val onKey: (ImeKeyAction) -> Unit,
        private val handler: Handler,
        private val shift: () -> ShiftState,
    ) : View(context) {
        private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
        private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeWidth = dp(1.6f)
            color = KeyboardSpec.COLOR_TEXT
        }
        private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = spec.textColor
            textAlign = Paint.Align.CENTER
            typeface = Typeface.create("sans-serif", Typeface.NORMAL)
            textSize = sp(spec.textSize)
        }
        private val languageIcon: Bitmap? = if (spec.kind == KeyboardSpec.Kind.SymbolNav) null
            else when (spec.label) {
                "英" -> loadIcon("ime-icons/language-zh.png")
                "中" -> loadIcon("ime-icons/language-en.png")
                else -> null
            }
        private var pressed = false
        private var repeatStarted = false
        private var voiceLongPress = false
        fun updateKey(value: KeyboardSpec.Key): Boolean {
            if (pressed) return false
            spec = value
            textPaint.color = value.textColor
            textPaint.textSize = sp(value.textSize)
            invalidate()
            return true
        }
        private val startVoice = Runnable {
            if (pressed && spec.action == ImeKeyAction.Space) {
                voiceLongPress = true
                onKey(ImeKeyAction.VoiceStart)
            }
        }
        private val repeat = object : Runnable {
            override fun run() {
                if (!pressed) return
                repeatStarted = true
                onKey(spec.action)
                handler.postDelayed(this, 50)
            }
        }

        init {
            setOnTouchListener { _, event ->
                when (event.actionMasked) {
                    MotionEvent.ACTION_DOWN -> {
                        pressed = true
                        repeatStarted = false
                        voiceLongPress = false
                        invalidate()
                        if (spec.action == ImeKeyAction.Space) {
                            handler.postDelayed(startVoice, ViewConfiguration.getLongPressTimeout().toLong())
                        } else if (spec.repeatable) handler.postDelayed(repeat, 400)
                    }
                    MotionEvent.ACTION_UP -> {
                        if (spec.action == ImeKeyAction.Space) {
                            handler.removeCallbacks(startVoice)
                            onKey(if (voiceLongPress) ImeKeyAction.VoiceStop else ImeKeyAction.Space)
                        } else if (!spec.repeatable || !repeatStarted) {
                            onKey(spec.action)
                        }
                        pressed = false
                        invalidate()
                        handler.removeCallbacks(repeat)
                        repeatStarted = false
                    }
                    MotionEvent.ACTION_CANCEL -> {
                        handler.removeCallbacks(startVoice)
                        if (voiceLongPress) onKey(ImeKeyAction.VoiceCancel)
                        pressed = false
                        invalidate()
                        handler.removeCallbacks(repeat)
                        repeatStarted = false
                    }
                }
                true
            }
        }

        override fun onDetachedFromWindow() {
            pressed = false
            handler.removeCallbacks(startVoice)
            handler.removeCallbacks(repeat)
            super.onDetachedFromWindow()
        }

        override fun onDraw(canvas: Canvas) {
            val radius = dp(if (spec.kind == KeyboardSpec.Kind.Symbol ||
                spec.kind == KeyboardSpec.Kind.SymbolNav) 5f else KeyboardSpec.CORNER_DP.toFloat())
            val segment = spec.action is ImeKeyAction.Segment
            fill.color = if (pressed) {
                if (segment) KeyboardSpec.COLOR_WHITE else KeyboardSpec.COLOR_PRESS
            } else spec.background
            if (spec.kind != KeyboardSpec.Kind.Punctuation || pressed ||
                segment && spec.background == KeyboardSpec.COLOR_WHITE) {
                if (spec.kind == KeyboardSpec.Kind.SymbolNav && spec.background == KeyboardSpec.COLOR_FUNC) {
                    canvas.drawCircle(width / 2f, height / 2f, minOf(width, height) / 2f, fill)
                } else {
                    canvas.drawRoundRect(0f, 0f, width.toFloat(), height.toFloat(), radius, radius, fill)
                }
            }
            if (spec.kind == KeyboardSpec.Kind.Shift) {
                val icon = when (shift()) {
                    ShiftState.Off -> R.drawable.search_en_ime_shift
                    ShiftState.Once -> R.drawable.search_en_ime_shift_on
                    ShiftState.Locked -> R.drawable.search_en_ime_shift_lock
                }
                drawIcon(canvas, icon, 16f, if (shift() == ShiftState.Locked) 51f / 48f else 51f / 45f)
                return
            }
            if (spec.action == ImeKeyAction.Backspace) {
                drawIcon(canvas, R.drawable.ime_backspace,
                    KeyboardSpec.BACKSPACE_ICON_HEIGHT_DP, KeyboardSpec.BACKSPACE_ICON_RATIO)
                return
            }
            if (spec.action == ImeKeyAction.Space) {
                drawIcon(canvas, R.drawable.search_zh_ime_mic, 16f, 37f / 48f)
                return
            }
            languageIcon?.let { icon ->
                val iconHeight = dp(19f)
                val iconWidth = icon.width * iconHeight / icon.height.toFloat()
                val dst = RectF((width - iconWidth) / 2f, (height - iconHeight) / 2f,
                    (width + iconWidth) / 2f, (height + iconHeight) / 2f)
                canvas.drawBitmap(icon, null, dst, fill.apply { color = KeyboardSpec.COLOR_WHITE })
                return
            }
            val cx = width / 2f
            val baseline = height / 2f - (textPaint.ascent() + textPaint.descent()) / 2f
            if (spec.kind == KeyboardSpec.Kind.SymbolNav && spec.label == "◷") {
                stroke.color = spec.textColor
                stroke.strokeWidth = dp(1.5f)
                canvas.drawCircle(cx, height / 2f, dp(8f), stroke)
                canvas.drawLine(cx, height / 2f, cx, height / 2f - dp(5f), stroke)
                canvas.drawLine(cx, height / 2f, cx + dp(4f), height / 2f, stroke)
                return
            }
            val navLines = if (spec.kind == KeyboardSpec.Kind.SymbolNav) when (spec.label) {
                "{}" -> listOf("{ }", "« »")
                "$¥" -> listOf("$¥", "£€")
                "+=" -> listOf("+=", "×÷")
                "一二" -> listOf("一二", "三四")
                else -> null
            } else null
            if (navLines != null) {
                textPaint.textSize = sp(10f)
                canvas.drawText(navLines[0], cx, height / 2f - dp(1f), textPaint)
                canvas.drawText(navLines[1], cx, height / 2f + dp(9f), textPaint)
                return
            }
            if (spec.hint.isNotEmpty()) {
                canvas.drawText(spec.hint, cx, baseline, textPaint)
            } else if (spec.label.isNotEmpty()) {
                val drawX = if (spec.kind == KeyboardSpec.Kind.Punctuation &&
                    spec.action is ImeKeyAction.Text) {
                    val bounds = android.graphics.Rect()
                    textPaint.getTextBounds(spec.label, 0, spec.label.length, bounds)
                    cx + textPaint.measureText(spec.label) / 2f - (bounds.left + bounds.right) / 2f
                } else cx
                canvas.drawText(spec.label, drawX, baseline, textPaint)
            }
        }

        private fun drawIcon(canvas: Canvas, resource: Int, heightDp: Float, ratio: Float) {
            val iconHeight = dp(heightDp)
            val iconWidth = iconHeight * ratio
            val cx = width / 2f
            val cy = height / 2f
            context.getDrawable(resource)?.mutate()?.apply {
                setBounds((cx - iconWidth / 2f).toInt(), (cy - iconHeight / 2f).toInt(),
                    (cx + iconWidth / 2f).toInt(), (cy + iconHeight / 2f).toInt())
                draw(canvas)
            }
        }

        private fun dp(value: Float): Float {
            return TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics)
        }

        private fun sp(value: Float): Float {
            return TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, value, resources.displayMetrics)
        }

        private fun loadIcon(path: String): Bitmap? = runCatching {
            context.assets.open(path).use { BitmapFactory.decodeStream(it) }
        }.getOrNull()
    }
}
