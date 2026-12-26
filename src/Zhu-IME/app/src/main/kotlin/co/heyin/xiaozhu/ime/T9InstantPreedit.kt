package co.heyin.xiaozhu.ime

/** Unknown readings stay pending until the background decoder resolves them. */
internal object T9InstantPreedit {
    fun display(raw: String, previews: Map<String, String>): String =
        raw.split('\'').joinToString(" ") { segment ->
            if (segment.isNotEmpty() && segment.all { it in '2'..'9' })
                previews[segment] ?: "…"
            else segment
        }.trim()
}
