package co.heyin.xiaozhu.ime

import android.text.Spanned
import android.text.style.ReplacementSpan

internal object VisibleCharacterDeletion {
    fun utf16Length(beforeCursor: CharSequence): Int {
        if (beforeCursor.isEmpty()) return 1
        val end = beforeCursor.length
        if (beforeCursor is Spanned) {
            val spanStart = beforeCursor.getSpans(0, end, ReplacementSpan::class.java)
                .filter { beforeCursor.getSpanEnd(it) == end }
                .minOfOrNull { beforeCursor.getSpanStart(it) }
            if (spanStart != null && spanStart in 0 until end) return end - spanStart
        }
        val text = beforeCursor.toString()
        var start = Character.offsetByCodePoints(text, end, -1)
        var current = text.codePointAt(start)
        if (isRegionalIndicator(current) && start > 0) {
            val previous = text.codePointBefore(start)
            if (isRegionalIndicator(previous)) return end - Character.offsetByCodePoints(text, start, -1)
        }
        while (start > 0) {
            val previous = text.codePointBefore(start)
            if (isExtend(current) || current == 0x200D || previous == 0x200D) {
                start = Character.offsetByCodePoints(text, start, -1)
                current = previous
            } else break
        }
        return end - start
    }

    private fun isRegionalIndicator(codePoint: Int) = codePoint in 0x1F1E6..0x1F1FF

    private fun isExtend(codePoint: Int) =
        codePoint in 0xFE00..0xFE0F || codePoint in 0xE0100..0xE01EF ||
            codePoint in 0x1F3FB..0x1F3FF || codePoint == 0x20E3 ||
            Character.getType(codePoint) == Character.NON_SPACING_MARK.toInt() ||
            Character.getType(codePoint) == Character.COMBINING_SPACING_MARK.toInt()
}
