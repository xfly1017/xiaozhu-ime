package co.heyin.xiaozhu.ime

internal object CompositeCharacterCandidates {
    data class Match(val description: String, val character: String, val reading: String)

    private val repeatedThree = mapOf(
        "niu" to Match("三个牛", "犇", "bēn"),
        "mu" to Match("三个木", "森", "sēn"),
        "shui" to Match("三个水", "淼", "miǎo"),
        "huo" to Match("三个火", "焱", "yàn"),
        "tu" to Match("三个土", "垚", "yáo"),
        "jin" to Match("三个金", "鑫", "xīn"),
        "ma" to Match("三个马", "骉", "biāo"),
        "yang" to Match("三个羊", "羴", "shān"),
        "yu" to Match("三个鱼", "鱻", "xiān"),
        "quan" to Match("三个犬", "猋", "biāo"),
        "shi" to Match("三个石", "磊", "lěi"),
        "ri" to Match("三个日", "晶", "jīng"),
        "kou" to Match("三个口", "品", "pǐn"),
        "ren" to Match("三个人", "众", "zhòng"),
    )

    fun match(raw: String): Match? {
        val normalized = raw.lowercase().replace("'", "")
        if (normalized.any { it !in 'a'..'z' }) return null
        val component = normalized.removePrefix("sange")
        if (component == normalized) return null
        return repeatedThree[component]
    }

    fun label(match: Match): String = "${match.character}（${match.reading}）"
}
