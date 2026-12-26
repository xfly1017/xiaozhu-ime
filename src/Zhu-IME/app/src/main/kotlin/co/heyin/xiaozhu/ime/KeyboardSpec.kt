package co.heyin.xiaozhu.ime

/** Keyboard geometry uses canvas percentages. */
object KeyboardSpec {
    const val COLOR_ROOT = 0xFFE2E3E8.toInt()
    const val COLOR_KEY = 0xFFFCFCFC.toInt()
    const val COLOR_FUNC = 0xFFCFD2D9.toInt()
    const val COLOR_PRESS = COLOR_FUNC
    const val COLOR_TEXT = 0xFF151716.toInt()
    const val COLOR_CANDIDATE = 0xFF020202.toInt()
    const val COLOR_HILITE = 0xFF61B861.toInt()
    const val COLOR_WHITE = 0xFFFFFFFF.toInt()
    const val KEY_HEIGHT_DP = 52
    const val VERTICAL_GAP_DP = 5
    const val BOTTOM_PAD_DP = 14
    const val CORNER_DP = 7
    const val CANDIDATE_H_DP = 30
    const val COMPOSITION_H_DP = 22
    // All default toolbar circles share the + button size; left backgrounds use the key edge.
    const val TOOLBAR_BUTTON_DP = 30
    const val TOOLBAR_ICON_PADDING_DP = 8
    const val LEFT_EDGE_FRACTION = 0.04f
    const val RIGHT_EDGE_FRACTION = 0.9573f
    const val TOOLBAR_SPACER_DP = 4
    const val DEFAULT_HEIGHT_DP = COMPOSITION_H_DP + CANDIDATE_H_DP + TOOLBAR_SPACER_DP +
        4 * KEY_HEIGHT_DP + 3 * VERTICAL_GAP_DP + BOTTOM_PAD_DP
    const val BACKSPACE_ICON_HEIGHT_DP = 14f
    const val BACKSPACE_ICON_RATIO = 54f / 42f
    const val SYMBOL_KEY_HEIGHT_DP = 44
    const val SYMBOL_ROW_GAP_DP = 10
    const val SYMBOL_NAV_GAP_DP = 16
    const val SYMBOL_NAV_HEIGHT_DP = 28
    const val SYMBOL_BOTTOM_PAD_DP = 39

    enum class Kind { Letter, Func, Accent, Shift, Punctuation, Symbol, SymbolNav }

    data class Key(
        val x: Float,
        val row: Float,
        val w: Float,
        val rows: Float,
        val label: String,
        val hint: String = "",
        val action: ImeKeyAction,
        val kind: Kind = Kind.Letter,
        val textSize: Float = 17.33f,
        val repeatable: Boolean = false,
        val background: Int = COLOR_KEY,
        val textColor: Int = COLOR_TEXT,
    )

    fun chinese(
        enterLabel: String,
        segments: List<Pair<String, String>> = emptyList(),
        selectedSegment: String? = null,
    ): List<Key> {
        val marks = if (segments.isEmpty()) listOf("，", "。", "？", "！") else segments.map { it.first }
        val left = ArrayList<Key>(marks.size)
        val leftRowHeight = if (segments.isEmpty()) 3f / marks.size else 3f / 4
        marks.forEachIndexed { index, mark ->
            left.add(
                Key(
                    x = 4.00f,
                    row = index * leftRowHeight,
                    w = 15.56f,
                    rows = leftRowHeight,
                    label = mark,
                    action = if (segments.isEmpty()) ImeKeyAction.Text(mark)
                        else ImeKeyAction.Segment(segments[index].second),
                    kind = Kind.Punctuation,
                    textSize = 16f,
                    background = if (segments.isNotEmpty() && segments[index].second == selectedSegment)
                        COLOR_WHITE else COLOR_FUNC,
                ),
            )
        }
        return left + listOf(
            letter(21.16f, 0f, 18.22f, "1", "@#", ImeKeyAction.Text("1"), 17.33f),
            letter(40.89f, 0f, 18.13f, "2", "ABC", ImeKeyAction.T9Digit('2'), 15.6f),
            letter(60.44f, 0f, 18.22f, "3", "DEF", ImeKeyAction.T9Digit('3'), 15.6f),
            func(80.17f, 0f, 15.56f, 1f, "⌫", ImeKeyAction.Backspace, 16f, repeatable = true),
            letter(21.16f, 1f, 18.22f, "4", "GHI", ImeKeyAction.T9Digit('4'), 15.6f),
            letter(40.89f, 1f, 18.13f, "5", "JKL", ImeKeyAction.T9Digit('5'), 15.6f),
            letter(60.44f, 1f, 18.22f, "6", "MNO", ImeKeyAction.T9Digit('6'), 15.6f),
            func(80.17f, 1f, 15.56f, 1f, "重输", ImeKeyAction.Clear, 14f),
            letter(21.16f, 2f, 18.22f, "7", "PQRS", ImeKeyAction.T9Digit('7'), 15.6f),
            letter(40.89f, 2f, 18.13f, "8", "TUV", ImeKeyAction.T9Digit('8'), 15.6f),
            letter(60.44f, 2f, 18.22f, "9", "WXYZ", ImeKeyAction.T9Digit('9'), 15.6f),
            func(80.17f, 2f, 15.56f, 2f, enterLabel, ImeKeyAction.Enter, 14f),
            func(4.00f, 3f, 15.56f, 1f, "符号", ImeKeyAction.Switch(ImeLayout.Symbols), 14f),
            letter(21.16f, 3f, 12.27f, "123", "", ImeKeyAction.Switch(ImeLayout.Number), 16f),
            letter(34.94f, 3f, 30.04f, "", "", ImeKeyAction.Space, 16f),
            Key(
                x = 66.40f,
                row = 3f,
                w = 12.27f,
                rows = 1f,
                label = "英",
                action = ImeKeyAction.Switch(ImeLayout.English),
                kind = Kind.Letter,
                textSize = 11f,
                textColor = COLOR_HILITE,
            ),
        )
    }

    fun english(shift: ShiftState, enterLabel: String): List<Key> {
        val upper = shift != ShiftState.Off
        fun row1(): List<Key> {
            val letters = "qwertyuiop"
            val widths = floatArrayOf(8.09f, 8.18f, 8.18f, 8.18f, 8.18f, 8.18f, 8.18f, 8.18f, 8.09f, 8.09f)
            val gaps = floatArrayOf(1.24f, 1.24f, 1.24f, 1.24f, 1.24f, 1.24f, 1.24f, 1.24f, 1.33f)
            return letterRow(3.56f, 0f, letters, widths, gaps, upper, 20f)
        }
        fun row2(): List<Key> {
            val letters = "asdfghjkl"
            val widths = floatArrayOf(8.09f, 8.18f, 8.18f, 8.18f, 8.18f, 8.18f, 8.18f, 8.09f, 8.09f)
            val gaps = floatArrayOf(1.24f, 1.24f, 1.33f, 1.33f, 1.24f, 1.33f, 1.24f, 1.42f)
            return letterRow(8.09f, 1f, letters, widths, gaps, upper, 20f)
        }
        fun row3(): List<Key> {
            val letters = "zxcvbnm"
            val widths = floatArrayOf(8.18f, 8.18f, 8.18f, 8.18f, 8.18f, 8.18f, 8.18f)
            val gaps = floatArrayOf(1.16f, 1.24f, 1.16f, 1.16f, 1.24f, 1.16f)
            return listOf(
                Key(
                    x = 3.47f,
                    row = 2f,
                    w = 11.47f,
                    rows = 1f,
                    label = "",
                    action = ImeKeyAction.Shift,
                    kind = Kind.Shift,
                    background = COLOR_FUNC,
                ),
            ) + letterRow(17.78f, 2f, letters, widths, gaps, upper, 20f) + listOf(
                func(85.83f, 2f, 11.47f, 1f, "⌫", ImeKeyAction.Backspace, 16f, repeatable = true),
            )
        }
        return row1() + row2() + row3() + listOf(
            func(3.56f, 3f, 17.42f, 1f, "123", ImeKeyAction.Switch(ImeLayout.Number), 14f),
            letter(22.94f, 3f, 8.18f, if (upper) "." else ",", "", ImeKeyAction.Text(if (upper) "." else ","), 16f),
            letter(32.19f, 3f, 34.31f, "", "", ImeKeyAction.Space, 16f),
            Key(
                x = 67.66f,
                row = 3f,
                w = 9.24f,
                rows = 1f,
                label = "中",
                action = ImeKeyAction.Switch(ImeLayout.Chinese),
                kind = Kind.Letter,
                textSize = 11f,
                textColor = COLOR_HILITE,
            ),
            func(77.97f, 3f, 18.31f, 1f, enterLabel, ImeKeyAction.Enter, 14f),
        )
    }

    fun number(): List<Key> {
        val col = floatArrayOf(4.00f, 27.28f, 50.56f, 73.84f)
        fun num(colIndex: Int, row: Float, value: String, action: ImeKeyAction) = Key(
            x = col[colIndex],
            row = row,
            w = 22.04f,
            rows = 1f,
            label = value,
            action = action,
            textSize = 21f,
        )
        return listOf(
            num(0, 0f, "1", ImeKeyAction.Text("1")),
            num(1, 0f, "2", ImeKeyAction.Text("2")),
            num(2, 0f, "3", ImeKeyAction.Text("3")),
            func(73.84f, 0f, 22.04f, 1f, "⌫", ImeKeyAction.Backspace, 16f,
                repeatable = true, background = COLOR_KEY),
            num(0, 1f, "4", ImeKeyAction.Text("4")),
            num(1, 1f, "5", ImeKeyAction.Text("5")),
            num(2, 1f, "6", ImeKeyAction.Text("6")),
            Key(
                x = 73.84f,
                row = 1f,
                w = 22.04f,
                rows = 3f,
                label = "完成",
                action = ImeKeyAction.Enter,
                kind = Kind.Accent,
                textSize = 14f,
                background = COLOR_HILITE,
                textColor = COLOR_WHITE,
            ),
            num(0, 2f, "7", ImeKeyAction.Text("7")),
            num(1, 2f, "8", ImeKeyAction.Text("8")),
            num(2, 2f, "9", ImeKeyAction.Text("9")),
            func(4.00f, 3f, 22.04f, 1f, "返回", ImeKeyAction.Switch(ImeLayout.Chinese), 14f,
                background = COLOR_KEY),
            num(1, 3f, "0", ImeKeyAction.Text("0")),
            num(2, 3f, ".", ImeKeyAction.Text(".")),
        )
    }

    fun symbols(category: Int = 0, recent: List<String> = emptyList()): List<Key> {
        val common = listOf(
            "_", "—", "；", "#", "%", "&", "^", "*", "+", "=",
            "-", "/", ":", "~", "(", ")", "…", "@", "“", "”",
            "°", "，", "、", "？", "！", ".", "：", "；",
        )
        val chineseMarks = listOf(
            "-", "/", "|", "\\", "【", "】", "“", "”", "「", "」",
            "～", "—", "：", "；", "《", "》", "¥", "#", "@", "·",
            "，", "、", "。", "？", "！", "…",
        )
        val englishMarks = listOf(
            "-", "−", "|", "#", "%", "&", "^", "*", "+", "=",
            "~", "/", ":", ";", "(", ")", "$", "@", "\"", "·",
            ".", ",", "?", "!", "...", "'",
        )
        val sets = listOf(
            common,
            listOf("{", "}", "[", "]", "（", "）", "〈", "〉", "《", "》", "「", "」", "『", "』", "【", "】", "〔", "〕", "﹛", "﹜", "<", ">", "«", "»", "‹", "›", "（", "）"),
            listOf("¥", "$", "€", "£", "¢", "₩", "₹", "₽", "฿", "₫", "￥", "＄", "％", "‰", "°", "℃", "℉", "㎡", "㎏", "㎞", "±", "×", "÷", "≈", "≠", "≤", "≥", "∞"),
            listOf("+", "−", "×", "÷", "=", "≠", "≈", "±", "%", "‰", "<", ">", "≤", "≥", "∞", "√", "∑", "∫", "∆", "π", "→", "←", "↑", "↓", "↔", "↕", "⇒", "⇐"),
            listOf("一", "二", "三", "四", "五", "六", "七", "八", "九", "十", "零", "百", "千", "万", "亿", "壹", "贰", "叁", "肆", "伍", "①", "②", "③", "④", "⑤", "⑥", "⑦", "⑧"),
            listOf("ā", "á", "ǎ", "à", "ē", "é", "ě", "è", "ī", "í", "ǐ", "ì", "ō", "ó", "ǒ", "ò", "ū", "ú", "ǔ", "ù", "ǖ", "ǘ", "ǚ", "ǜ", "ü", "ń", "ň", "ǹ"),
            listOf("あ", "い", "う", "え", "お", "か", "き", "く", "け", "こ", "さ", "し", "す", "せ", "そ", "た", "ち", "つ", "て", "と", "な", "に", "ぬ", "ね", "の", "は", "ひ", "ふ"),
        )
        val cells = when (category) {
            7 -> (recent + common.filterNot { it in recent }).take(26)
            8 -> chineseMarks
            9 -> englishMarks
            else -> sets.getOrElse(category) { common }
        }
        val keys = ArrayList<Key>(40)
        cells.take(20).forEachIndexed { index, mark ->
            keys.add(symbolKey(index % 10, index / 10, mark, ImeKeyAction.Text(mark)))
        }
        keys.add(symbolThirdRowKey(0, "123", ImeKeyAction.Switch(ImeLayout.Number), COLOR_FUNC))
        cells.drop(20).take(6).forEachIndexed { index, mark ->
            keys.add(symbolThirdRowKey(index + 1, mark, ImeKeyAction.Text(mark)))
        }
        keys.add(symbolThirdRowKey(7, "⌫", ImeKeyAction.Backspace, COLOR_FUNC))
        val navigation = listOf(
            "←" to ImeKeyAction.Switch(ImeLayout.Chinese),
            "◷" to ImeKeyAction.SymbolCategory(7),
            "中" to ImeKeyAction.SymbolCategory(8),
            "英" to ImeKeyAction.SymbolCategory(9),
            "{}" to ImeKeyAction.SymbolCategory(1),
            "$¥" to ImeKeyAction.SymbolCategory(2),
            "+=" to ImeKeyAction.SymbolCategory(3),
            "一二" to ImeKeyAction.SymbolCategory(4),
            "ǎ" to ImeKeyAction.SymbolCategory(5),
            "あ" to ImeKeyAction.SymbolCategory(6),
        )
        navigation.forEachIndexed { index, (label, action) ->
            val center = floatArrayOf(8.8f, 21.3f, 30f, 38.7f, 47.4f, 56f, 64.6f, 73.3f, 81.9f, 91.4f)[index]
            keys.add(Key(
                x = if (index == 0) 4f else center - 4.2f,
                row = 3f,
                w = if (index == 0) 11.3f else 8.4f,
                rows = 1f,
                label = label,
                action = action,
                kind = Kind.SymbolNav,
                textSize = if (index == 0) 20f else if (index == 1) 18f else 14f,
                background = if (index == 0) 0xFF20C9A4.toInt()
                    else if (action is ImeKeyAction.SymbolCategory && action.index == category) COLOR_FUNC
                    else COLOR_ROOT,
                textColor = if (index == 0) COLOR_WHITE else 0xFF888B91.toInt(),
            ))
        }
        return keys
    }

    private fun symbolKey(
        column: Int,
        row: Int,
        label: String,
        action: ImeKeyAction,
        background: Int = COLOR_KEY,
        textColor: Int = COLOR_TEXT,
    ) = Key(
        x = 4f + column * 9.34f,
        row = row.toFloat(),
        w = 8.0f,
        rows = 1f,
        label = label,
        action = action,
        kind = if (row == 3) Kind.SymbolNav else Kind.Symbol,
        textSize = if (label == "◷") 18f else if (row == 3 || label == "123") 14f else 20f,
        repeatable = action == ImeKeyAction.Backspace,
        background = background,
        textColor = textColor,
    )

    private fun symbolThirdRowKey(
        column: Int,
        label: String,
        action: ImeKeyAction,
        background: Int = COLOR_KEY,
    ) = Key(
        x = if (column == 0) 4f else if (column == 7) 84.9f else 17.8f + (column - 1) * 11.1f,
        row = 2f,
        w = if (column == 0 || column == 7) 11.3f else 9.6f,
        rows = 1f,
        label = label,
        action = action,
        kind = Kind.Symbol,
        textSize = if (column == 0) 14f else 20f,
        repeatable = action == ImeKeyAction.Backspace,
        background = background,
    )

    private fun letter(
        x: Float,
        row: Float,
        w: Float,
        label: String,
        hint: String,
        action: ImeKeyAction,
        textSize: Float,
    ) = Key(x, row, w, 1f, label, hint, action, Kind.Letter, textSize)

    private fun func(
        x: Float,
        row: Float,
        w: Float,
        rows: Float,
        label: String,
        action: ImeKeyAction,
        textSize: Float,
        repeatable: Boolean = false,
        background: Int = COLOR_FUNC,
        textColor: Int = COLOR_TEXT,
    ) = Key(x, row, w, rows, label, "", action, Kind.Func, textSize, repeatable, background, textColor)

    private fun letterRow(
        startX: Float,
        row: Float,
        letters: String,
        widths: FloatArray,
        gaps: FloatArray,
        upper: Boolean,
        textSize: Float,
    ): List<Key> {
        val keys = ArrayList<Key>(letters.length)
        var x = startX
        letters.forEachIndexed { index, ch ->
            val shown = if (upper) ch.uppercaseChar().toString() else ch.toString()
            keys.add(letter(x, row, widths[index], shown, "", ImeKeyAction.Text(shown), textSize))
            x += widths[index]
            if (index < gaps.size) x += gaps[index]
        }
        return keys
    }
}
