package co.heyin.xiaozhu.ime

import java.io.BufferedReader
import java.io.InputStream
import java.io.InputStreamReader
import java.nio.charset.StandardCharsets
import kotlin.math.ln

/** Prefix lookup over the Apache-2.0 AOSP PinyinIME dictionary. */
class PinyinDictionary(private val entries: List<Entry>) {
    private val instantReadings = entries.groupBy { it.t9 }.mapValues { (_, values) -> values.maxBy { it.weight } }
    private val instantPrefixes = HashMap<String, Entry>().apply {
        for (entry in this@PinyinDictionary.entries) for (length in 1..minOf(64, entry.t9.length)) {
            val key = entry.t9.take(length)
            if ((get(key)?.weight ?: Int.MIN_VALUE) < entry.weight) put(key, entry)
        }
    }

    /** Immutable dictionary lookup and bounded word segmentation; no candidate search or core lock. */
    fun instantPreedit(raw: String): String = raw.split('\'').joinToString(" ") { code ->
        if (code.isEmpty() || code.any { it !in '2'..'9' }) code
        else {
            var reading: String? = null
            for (allowPrefix in listOf(false, true)) {
            val scores = DoubleArray(code.length + 1) { Double.NEGATIVE_INFINITY }
            val visible = arrayOfNulls<String>(code.length + 1)
            scores[0] = 0.0
            visible[0] = ""
            for (end in 1..code.length) for (start in maxOf(0, end - 64) until end) {
                val before = visible[start] ?: continue
                val part = code.substring(start, end)
                val entry = instantReadings[part] ?: if (allowPrefix && end == code.length) instantPrefixes[part] else null
                if (entry == null) continue
                val score = scores[start] + ln(maxOf(1, entry.weight).toDouble()) - 25.0 +
                    3.0 * (entry.pinyin.count { it == ' ' })
                if (score > scores[end]) {
                    scores[end] = score
                    var letters = 0
                    val spelling = entry.pinyin.takeWhile { ch ->
                        if (ch in 'a'..'z') letters++
                        letters <= part.length
                    }.trim()
                    visible[end] = if (before.isEmpty()) spelling else "$before $spelling"
                }
            }
            reading = visible.last()
            if (reading != null) break
            }
            reading ?: code.mapNotNull { instantPrefixes[it.toString()]?.compact?.firstOrNull() }.joinToString("")
        }
    }.trim()
    data class Candidate(val word: String, val suffix: String, val label: String = "", val reading: String = "", val mature: Boolean = false)

    /** Resolve the visible candidate against the keys, without changing the input or its tail. */
    fun candidatePreedit(raw: String, candidate: Candidate): String? {
        if (raw.none { it in '2'..'9' }) return null
        val tail = candidate.suffix
        if (tail.isNotEmpty() && !raw.endsWith(tail)) return null
        val consumed = raw.dropLast(tail.length).trimEnd('\'', ' ')
        val pattern = consumed.filter { it in 'a'..'z' || it in '2'..'9' }
        val boundaries = mutableSetOf<Int>()
        var offset = 0
        for (ch in consumed) {
            if (ch == '\'' || ch == ' ') boundaries.add(offset)
            else offset++
        }
        fun matches(entry: Entry, start: Int): Boolean {
            if (start + entry.compact.length > pattern.length) return false
            val ends = entry.pinyin.split(' ').runningFold(start) { end, syllable -> end + syllable.length }.toSet()
            if (boundaries.any { it > start && it < start + entry.compact.length && it !in ends }) return false
            return entry.compact.indices.all { index ->
                val key = pattern[start + index]
                key == if (key in '2'..'9') entry.t9[index] else entry.compact[index]
            }
        }
        val direct = byWord[candidate.word].orEmpty()
            .filter { it.compact.length == pattern.length && matches(it, 0) }
            .maxByOrNull { it.weight }?.pinyin
        val reading = direct ?: run {
            var paths = mapOf(0 to "")
            for (character in candidate.word.map { it.toString() }) {
                val next = LinkedHashMap<Int, String>()
                for ((start, prefix) in paths) {
                    for (entry in singleCharacterEntries[character].orEmpty().sortedByDescending { it.weight }) {
                        if (matches(entry, start)) next.putIfAbsent(start + entry.compact.length,
                            listOf(prefix, entry.pinyin).filter { it.isNotEmpty() }.joinToString(" "))
                    }
                }
                paths = next
                if (paths.isEmpty()) return null
            }
            paths[pattern.length]
        } ?: return null
        return listOf(reading, if (tail.isEmpty()) "" else instantPreedit(tail))
            .filter { it.isNotEmpty() }.joinToString(" ")
    }
    fun instantCandidates(raw: String): List<Candidate> {
        if (raw.isEmpty() || raw.any { it !in '2'..'9' }) return emptyList()
        instantReadings[raw]?.let { return listOf(Candidate(it.word, "")) }
        for (length in raw.length - 1 downTo 1) {
            val entry = instantReadings[raw.take(length)] ?: continue
            return listOf(Candidate(entry.word, raw.substring(length)))
        }
        return emptyList()
    }
    private val byCompact: java.util.NavigableMap<String, List<Entry>> by lazy {
        java.util.TreeMap(entries.groupBy { it.compact })
    }
    private val byT9: java.util.NavigableMap<String, List<Entry>> by lazy {
        java.util.TreeMap(entries.groupBy { it.t9 })
    }
    private val byFirstSyllable: Map<String, List<Entry>> by lazy {
        entries.groupBy { it.pinyin.substringBefore(' ') }
    }
    private val byWord: Map<String, List<Entry>> by lazy { entries.groupBy { it.word } }
    private val topT9Prefixes: Map<String, List<Entry>> by lazy { buildPrefixTop { it.t9 } }
    private val topCompactPrefixes: Map<String, List<Entry>> by lazy { buildPrefixTop { it.compact } }
    private val topT9Exact: Map<String, List<Entry>> by lazy {
        byT9.mapValues { (_, values) -> topWeighted(values, 48) }
    }
    private val topCompactExact: Map<String, List<Entry>> by lazy {
        byCompact.mapValues { (_, values) -> topWeighted(values, 48) }
    }
    private data class AbbreviationEntry(val entry: Entry, val syllables: List<String>)
    private val abbreviationsByInitial: Map<Char, List<AbbreviationEntry>> by lazy {
        entries.asSequence().mapNotNull { entry ->
            val syllables = entry.pinyin.split(' ')
            if (syllables.size !in 2..6 || syllables.any { it.isEmpty() }) null
            else AbbreviationEntry(entry, syllables)
        }.groupBy { it.syllables.first().first() }
    }
    private val twoKeyAbbreviations: Map<String, List<AbbreviationEntry>> by lazy {
        abbreviationsByInitial.values.asSequence().flatten()
            .filter { it.syllables.size == 2 }
            .groupBy { item -> item.syllables.joinToString("") { it.first().toString() } }
    }
    data class Match(val entries: List<Entry>, val suffix: String)

    data class Entry(
        val word: String,
        val pinyin: String,
        val compact: String,
        val t9: String,
        val weight: Int,
    )

    fun queryLetters(code: String, limit: Int = 30): List<Entry> {
        val needle = compactPinyin(code)
        if (needle.isEmpty()) return emptyList()
        return query(needle, limit, byCompact)
    }

    fun queryT9(digits: String, limit: Int = 30): List<Entry> {
        val needle = digits.filter { it in '2'..'9' }
        if (needle.isEmpty()) return emptyList()
        return query(needle, limit, byT9)
    }

    /** Confirmed letters must stay exact; only still-unresolved digits use T9 matching. */
    fun queryRaw(raw: String, limit: Int = 30): List<Entry> {
        if ('\'' in raw) return queryDelimited(raw, limit)
        val pattern = raw.lowercase().filter { it in 'a'..'z' || it in '2'..'9' }
        if (pattern.isEmpty()) return emptyList()
        if (pattern.all { it in 'a'..'z' }) return queryLetters(pattern, limit)
        if (pattern.all { it in '2'..'9' }) return queryT9(pattern, limit)
        val exact = ArrayList<Entry>()
        val prefix = ArrayList<Entry>()
        for (entry in entries) {
            if (pattern.length > entry.compact.length) continue
            if (pattern.indices.any { index ->
                    if (pattern[index] in 'a'..'z') pattern[index] != entry.compact[index]
                    else pattern[index] != entry.t9[index]
                }) continue
            if (pattern.length == entry.compact.length) exact.add(entry) else prefix.add(entry)
        }
        exact.sortByDescending { it.weight }
        prefix.sortByDescending { it.weight }
        return (exact.asSequence() + prefix.asSequence()).take(limit).toList()
    }

    private fun queryDelimited(raw: String, limit: Int): List<Entry> {
        val parts = raw.lowercase().split('\'').filter { it.isNotEmpty() }
        if (parts.isEmpty()) return emptyList()
        val first = parts.first()
        val pool = if (first.all { it in 'a'..'z' }) {
            byFirstSyllable[first].orEmpty()
        } else {
            byFirstSyllable.asSequence().filter { (syllable, _) ->
                matchesSyllable(first, syllable, complete = true)
            }.flatMap { it.value.asSequence() }.toList()
        }
        val exact = ArrayList<Entry>()
        val prefix = ArrayList<Entry>()
        for (entry in pool) {
            val reading = entry.pinyin.split(' ')
            if (reading.size < parts.size) continue
            if (parts.indices.any { index ->
                    !matchesSyllable(parts[index], reading[index], complete = index < parts.lastIndex)
                }) continue
            if (reading.size == parts.size && parts.last().length == reading.last().length) {
                exact.add(entry)
            } else {
                prefix.add(entry)
            }
        }
        exact.sortByDescending { it.weight }
        prefix.sortByDescending { it.weight }
        return (exact.asSequence() + prefix.asSequence()).take(limit).toList()
    }

    private fun matchesSyllable(code: String, syllable: String, complete: Boolean): Boolean {
        if ((complete && code.length != syllable.length) || code.length > syllable.length) return false
        val t9 = toT9(syllable)
        return code.indices.all { index ->
            val ch = code[index]
            if (ch in 'a'..'z') ch == syllable[index] else ch == t9[index]
        }
    }

    private fun firstConfirmedSyllable(raw: String, limit: Int): List<Entry> {
        val first = raw.substringBefore('\'').lowercase()
        val matches = if (first.all { it in 'a'..'z' }) {
            byCompact[first].orEmpty()
        } else if (first.all { it in '2'..'9' }) {
            byT9[first].orEmpty()
        } else emptyList()
        return matches.filter { ' ' !in it.pinyin }.sortedByDescending { it.weight }.take(limit)
    }

    /** A long composition is a sequence of words, not one dictionary key. */
    fun queryRawWithFallback(raw: String, limit: Int = 30): Match {
        val full = queryRaw(raw, limit)
        if (full.isNotEmpty()) return Match(full, "")
        if ('\'' in raw) {
            val first = firstConfirmedSyllable(raw, limit)
            if (first.isNotEmpty()) return Match(first, raw.substringAfter('\'').trimStart('\'', ' '))
            return Match(emptyList(), raw)
        }
        val pattern = StringBuilder(raw.length)
        val rawEnd = ArrayList<Int>(raw.length)
        raw.lowercase().forEachIndexed { index, ch ->
            if (ch in 'a'..'z' || ch in '2'..'9') {
                pattern.append(ch)
                rawEnd.add(index + 1)
            }
        }
        var bestLength = 0
        val best = ArrayList<Entry>()
        if (pattern.all { it in 'a'..'z' || it in '2'..'9' } &&
            (pattern.all { it in 'a'..'z' } || pattern.all { it in '2'..'9' })) {
            val index = if (pattern[0] in 'a'..'z') byCompact else byT9
            for (length in pattern.length - 1 downTo 1) {
                val exact = index[pattern.substring(0, length)] ?: continue
                return Match(exact.sortedByDescending { it.weight }.take(limit),
                    raw.substring(rawEnd[length - 1]).trimStart('\'', ' '))
            }
            return Match(emptyList(), raw)
        }
        for (entry in entries) {
            val length = entry.compact.length
            if (length >= pattern.length || length < bestLength) continue
            var matched = true
            for (index in 0 until length) {
                val ch = pattern[index]
                if (if (ch in 'a'..'z') ch != entry.compact[index] else ch != entry.t9[index]) {
                    matched = false
                    break
                }
            }
            if (!matched) continue
            if (length > bestLength) {
                bestLength = length
                best.clear()
            }
            best.add(entry)
        }
        if (bestLength == 0) return Match(emptyList(), raw)
        best.sortByDescending { it.weight }
        val suffix = raw.substring(rawEnd[bestLength - 1]).trimStart('\'', ' ')
        return Match(best.take(limit), suffix)
    }

    /** Locate the untouched tail after selecting a prefix candidate. */
    fun suffixAfterWord(raw: String, word: String): String? {
        val pattern = StringBuilder(raw.length)
        val rawEnd = ArrayList<Int>(raw.length)
        raw.lowercase().forEachIndexed { index, ch ->
            if (ch in 'a'..'z' || ch in '2'..'9') {
                pattern.append(ch)
                rawEnd.add(index + 1)
            }
        }
        var bestLength = 0
        for (entry in byWord[word].orEmpty()) {
            if (entry.compact.length > pattern.length ||
                entry.compact.length <= bestLength) continue
            if (entry.compact.indices.any { index ->
                    val ch = pattern[index]
                    if (ch in 'a'..'z') ch != entry.compact[index] else ch != entry.t9[index]
                }) continue
            bestLength = entry.compact.length
        }
        if (bestLength == 0 && word.length > 1) {
            var positions = setOf(0)
            for (character in word.map { it.toString() }) {
                val readings = singleCharacterEntries[character] ?: return null
                positions = positions.flatMap { start ->
                    readings.mapNotNull { entry ->
                        val end = start + entry.compact.length
                        if (end <= pattern.length && entry.compact.indices.all { offset ->
                                val typed = pattern[start + offset]
                                if (typed in 'a'..'z') typed == entry.compact[offset]
                                else typed == entry.t9[offset]
                            }) end else null
                    }
                }.toSet()
                if (positions.isEmpty()) return null
            }
            bestLength = positions.maxOrNull() ?: 0
        }
        if (bestLength == 0) return null
        return raw.substring(rawEnd[bestLength - 1]).trimStart('\'', ' ')
    }

    /** Dictionary candidates plus selectable prefixes, without replaying an input engine. */
    fun candidates(
        raw: String, limit: Int = 48, selectedCount: (String) -> Int = { 0 },
        trace: ((String, Long) -> Unit)? = null,
    ): List<Candidate> {
        val unique = LinkedHashMap<String, Candidate>()
        var stageStart = System.nanoTime()
        fun stage(name: String) {
            trace?.invoke(name, (System.nanoTime() - stageStart) / 1_000_000)
            stageStart = System.nanoTime()
        }
        if ('\'' in raw) {
            delimitedPhraseCandidates(raw, limit).forEach { unique.putIfAbsent(it.word, it) }
            stage("delimited")
            prefixPhraseCandidates(raw, limit).forEach { unique.putIfAbsent(it.word, it) }
            stage("prefixPhrase")
            abbreviationCandidates(raw, limit, selectedCount).forEach { unique.putIfAbsent(it.word, it) }
            stage("abbreviation")
            val suffix = raw.substringAfter('\'').trimStart('\'', ' ')
            firstConfirmedSyllable(raw, limit).forEach {
                unique.putIfAbsent(it.word, Candidate(it.word, suffix))
            }
            return unique.values.take(limit)
        }
        if (raw.all { it in '2'..'9' }) {
            bestT9Words(raw)?.takeIf { it.isNotEmpty() }?.let { words ->
                val sentence = words.joinToString("") { it.word }
                unique[sentence] = Candidate(sentence, "")
                val first = words.first()
                unique[first.word] = Candidate(first.word, raw.substring(first.t9.length))
            }
        }
        stage("bestT9")
        val rawMatches = queryRaw(raw, limit)
        stage("queryRaw")
        rawMatches.filter { it.compact.length == raw.length }.forEach {
            unique.putIfAbsent(it.word, Candidate(it.word, ""))
        }
        abbreviationCandidates(raw, limit, selectedCount).forEach { unique.putIfAbsent(it.word, it) }
        stage("abbreviation")
        rawMatches.filter { it.compact.length != raw.length }.forEach {
            unique.putIfAbsent(it.word, Candidate(it.word, ""))
        }
        prefixPhraseCandidates(raw, limit).forEach { unique.putIfAbsent(it.word, it) }
        stage("prefixPhrase")
        val pattern = raw.lowercase().filter { it in 'a'..'z' || it in '2'..'9' }
        val ends = raw.indices.filter { raw[it] in 'a'..'z' || raw[it] in '2'..'9' }
        val firstSyllableLength = if (pattern.all { it in 'a'..'z' }) {
            syllables().filter { pattern.startsWith(it) }.maxOfOrNull { it.length }
        } else if (pattern.all { it in '2'..'9' }) {
            t9SyllableReadings.keys.filter { pattern.startsWith(it) }.maxOfOrNull { it.length }
        } else null
        if (firstSyllableLength != null && firstSyllableLength < pattern.length) {
            val code = pattern.substring(0, firstSyllableLength)
            val index = if (pattern[0] in 'a'..'z') byCompact else byT9
            val suffix = raw.substring(ends[firstSyllableLength - 1] + 1).trimStart('\'', ' ')
            val exactTop = if (pattern[0] in '2'..'9') topT9Exact else topCompactExact
            exactTop[code].orEmpty().take(32).forEach {
                unique.putIfAbsent(it.word, Candidate(it.word, suffix))
            }
        }
        for (length in pattern.length - 1 downTo 1) {
            val prefix = pattern.substring(0, length)
            val matches = if (prefix.all { it in '2'..'9' }) byT9[prefix]
                else if (prefix.all { it in 'a'..'z' }) byCompact[prefix]
                else null
            if (matches.isNullOrEmpty()) continue
            val suffix = raw.substring(ends[length - 1] + 1).trimStart('\'', ' ')
            val exactTop = if (prefix[0] in '2'..'9') topT9Exact else topCompactExact
            exactTop[prefix].orEmpty().take(5).forEach {
                unique.putIfAbsent(it.word, Candidate(it.word, suffix))
            }
            if (unique.size >= limit) break
        }
        stage("prefixFallback")
        return unique.values.take(limit)
    }

    private fun abbreviationCandidates(
        raw: String, limit: Int, selectedCount: (String) -> Int,
    ): List<Candidate> {
        if (limit <= 0 || raw.length < 2 || raw.any { it !in 'a'..'z' && it !in '2'..'9' && it != '\'' }) {
            return emptyList()
        }
        val first = raw.first()
        val pool = if ('\'' !in raw && raw.length == 2) {
            if (raw.all { it in 'a'..'z' }) twoKeyAbbreviations[raw].orEmpty()
            else twoKeyAbbreviations.asSequence()
                .filter { (code, _) -> code.indices.all { index ->
                    raw[index] == code[index] || raw[index] == toT9(code[index].toString())[0]
                } }.flatMap { it.value.asSequence() }.toList()
        } else when (first) {
            in 'a'..'z' -> abbreviationsByInitial[first].orEmpty()
            in '2'..'9' -> "abcdefghijklmnopqrstuvwxyz".asSequence()
                .filter { toT9(it.toString()).first() == first }
                .flatMap { abbreviationsByInitial[it].orEmpty().asSequence() }.toList()
            else -> emptyList()
        }
        if ('\'' !in raw && raw.length == 2) {
            return pool.asSequence()
                .sortedByDescending { item ->
                    ln(item.entry.weight.coerceAtLeast(1).toDouble()) +
                        selectedCount(item.entry.word).coerceIn(0, 8) * 1.0
                }
                .map { Candidate(it.entry.word, "") }
                .distinctBy { it.word }
                .take(limit)
                .toList()
        }
        val delimited = '\'' in raw
        if (delimited && (raw.first() == '\'' || raw.last() == '\'' || "''" in raw)) return emptyList()
        val partCount = if (delimited) raw.count { it == '\'' } + 1 else 0
        val current = IntArray(raw.length + 1)
        val next = IntArray(raw.length + 1)
        return pool.asSequence().mapNotNull { item ->
            val syllables = item.syllables
            if (delimited && partCount != syllables.size) return@mapNotNull null
            val separators = if (delimited) syllables.size - 1 else 0
            if (raw.length < syllables.size + separators ||
                raw.length > syllables.sumOf { it.length } + separators) return@mapNotNull null
            val shortCount = abbreviationCount(raw, syllables, delimited, current, next) ?: return@mapNotNull null
            if (shortCount == 0) null else Triple(item.entry, shortCount,
                kotlin.math.ln(item.entry.weight.coerceAtLeast(1).toDouble()) +
                    selectedCount(item.entry.word).coerceIn(0, 8) * 1.0)
        }.sortedWith(compareBy<Triple<Entry, Int, Double>> { it.second }
            .thenByDescending { it.third })
            .map { Candidate(it.first.word, "") }
            .distinctBy { it.word }
            .take(limit).toList()
    }

    private fun abbreviationCount(
        raw: String, syllables: List<String>, delimited: Boolean,
        currentBuffer: IntArray, nextBuffer: IntArray,
    ): Int? {
        val unreachable = Int.MAX_VALUE
        var current = currentBuffer
        var next = nextBuffer
        current.fill(unreachable)
        current[0] = 0
        for (index in syllables.indices) {
            val syllable = syllables[index]
            next.fill(unreachable)
            for (offset in current.indices) {
                val previous = current[offset]
                if (previous == unreachable) continue
                fun advance(length: Int, short: Int) {
                    val end = offset + length
                    if (end > raw.length) return
                    for (position in 0 until length) {
                        val typed = raw[offset + position]
                        val spelling = syllable[position]
                        if (typed in 'a'..'z') {
                            if (typed != spelling) return
                        } else if (typed in '2'..'9') {
                            if (spelling !in 'a'..'z' || typed != T9_MAP[spelling - 'a']) return
                        } else return
                    }
                    val nextOffset = if (delimited && index < syllables.lastIndex) {
                        if (raw.getOrNull(end) != '\'') return
                        end + 1
                    } else end
                    next[nextOffset] = minOf(next[nextOffset], previous + short)
                }
                advance(syllable.length, 0)
                advance(1, 1)
                if (syllable.startsWith("zh") || syllable.startsWith("ch") || syllable.startsWith("sh")) {
                    advance(2, 1)
                }
            }
            val swap = current
            current = next
            next = swap
        }
        return current[raw.length].takeIf { it != unreachable }
    }

    /** Score complete T9 paths so a common later word can disambiguate an earlier syllable. */
    private fun bestT9Words(digits: String): List<Entry>? {
        if (digits.length < 4 || digits.any { it !in '2'..'9' }) return null
        val scores = DoubleArray(digits.length + 1) { Double.NEGATIVE_INFINITY }
        val chosen = arrayOfNulls<Entry>(digits.length)
        scores[digits.length] = 0.0
        for (start in digits.lastIndex downTo 0) {
            for (end in start + 1..minOf(digits.length, start + 24)) {
                if (!scores[end].isFinite()) continue
                val entry = byT9[digits.substring(start, end)]?.maxByOrNull { it.weight } ?: continue
                val syllables = entry.pinyin.count { it == ' ' } + 1
                val score = ln(entry.weight.coerceAtLeast(1).toDouble()) - 25.0 +
                    3.0 * (syllables - 1) + scores[end]
                if (score > scores[start]) {
                    scores[start] = score
                    chosen[start] = entry
                }
            }
        }
        if (chosen[0] == null) return null
        val words = ArrayList<Entry>()
        var offset = 0
        while (offset < digits.length) {
            val entry = chosen[offset] ?: return null
            words.add(entry)
            offset += entry.t9.length
        }
        return words
    }

    /** Match a complete dictionary word at the start of still-unsegmented input. */
    private fun prefixPhraseCandidates(raw: String, limit: Int): List<Candidate> {
        val normalized = raw.lowercase()
        val first = normalized.substringBefore('\'')
        val pool = when {
            '\'' in normalized && first.all { it in 'a'..'z' } -> byFirstSyllable[first].orEmpty()
            '\'' in normalized && first.all { it in '2'..'9' } ->
                byFirstSyllable.asSequence().filter { (syllable, _) -> toT9(syllable) == first }
                    .flatMap { it.value.asSequence() }.toList()
            normalized.all { it in 'a'..'z' } ->
                (1..normalized.length).asSequence().mapNotNull { byCompact[normalized.take(it)] }
                    .flatMap { it.asSequence() }.toList()
            normalized.all { it in '2'..'9' } ->
                (1..normalized.length).asSequence().mapNotNull { byT9[normalized.take(it)] }
                    .flatMap { it.asSequence() }.toList()
            else -> byFirstSyllable[normalized.takeWhile { it in 'a'..'z' }].orEmpty()
        }
        return pool.asSequence().filter { ' ' in it.pinyin }
            .mapNotNull { entry ->
                val boundaries = ArrayList<Int>()
                var length = 0
                entry.pinyin.split(' ').dropLast(1).forEach { length += it.length; boundaries.add(length) }
                var input = 0
                var spelled = 0
                while (input < normalized.length && spelled < entry.compact.length) {
                    val ch = normalized[input]
                    if (ch == '\'') {
                        if (spelled !in boundaries) break
                    } else if (ch in 'a'..'z' && ch == entry.compact[spelled] ||
                        ch in '2'..'9' && ch == entry.t9[spelled]) {
                        spelled++
                    } else break
                    input++
                }
                if (spelled != entry.compact.length) null
                else Candidate(entry.word, normalized.substring(input).trimStart('\'')) to entry.weight
            }
            .sortedByDescending { it.second }
            .map { it.first }
            .distinctBy { it.word }
            .take(limit)
            .toList()
    }

    private fun delimitedPhraseCandidates(raw: String, limit: Int): List<Candidate> {
        val parts = raw.lowercase().split('\'')
        if (parts.size < 2 || parts.any { it.isEmpty() }) return emptyList()
        val first = parts.first()
        val pool = if (first.all { it in 'a'..'z' }) byFirstSyllable[first].orEmpty()
            else byFirstSyllable.asSequence()
                .filter { (syllable, _) -> matchesSyllable(first, syllable, complete = true) }
                .flatMap { it.value.asSequence() }.toList()
        val phrases = pool.asSequence().mapNotNull { entry ->
            val spelling = entry.pinyin.split(' ')
            if (spelling.size < 2 || spelling.size > parts.size ||
                spelling.indices.any { index ->
                    !matchesSyllable(parts[index], spelling[index], complete = index < parts.lastIndex)
                }) null else entry
        }.sortedWith(compareByDescending<Entry> { it.pinyin.count { ch -> ch == ' ' } }
            .thenByDescending { it.weight }).take(limit).toList()
        val result = LinkedHashMap<String, Candidate>()
        phrases.forEach { entry ->
            val consumed = entry.pinyin.split(' ').size
            result.putIfAbsent(entry.word,
                Candidate(entry.word, parts.drop(consumed).joinToString("'")))
        }
        if (parts.size >= 4) {
            val fullWords = phrases.filter { it.pinyin.split(' ').size == parts.size }
            if (fullWords.isEmpty()) {
                for (split in 2..parts.size - 2) {
                    val left = phrases.filter { it.pinyin.split(' ').size == split }.take(3)
                    val rightParts = parts.drop(split)
                    val rightPool = if (rightParts.first().all { it in 'a'..'z' })
                        byFirstSyllable[rightParts.first()].orEmpty()
                    else emptyList()
                    val right = rightPool.asSequence().filter { entry ->
                        val spelling = entry.pinyin.split(' ')
                        spelling.size == rightParts.size && spelling.size >= 2 &&
                            spelling.indices.all { index ->
                                matchesSyllable(rightParts[index], spelling[index], complete = index < spelling.lastIndex)
                            }
                    }.sortedByDescending { it.weight }.take(3).toList()
                    left.forEach { firstWord ->
                        right.forEach { secondWord ->
                            result.putIfAbsent(firstWord.word + secondWord.word,
                                Candidate(firstWord.word + secondWord.word, ""))
                        }
                    }
                }
            }
        }
        return result.values.take(limit)
    }

    fun letterSegments(raw: String): List<Pair<String, String>> {
        if (raw.isEmpty() || raw.any { it !in 'a'..'z' }) return emptyList()
        if (raw in syllables()) return listOf(raw to raw)
        return syllables().asSequence()
            .filter { raw.startsWith(it) && it.length < raw.length }
            .distinct()
            .sortedByDescending { it.length }
            .take(12)
            .map { it to "${it}'${raw.substring(it.length)}" }
            .toList()
    }

    private val singleCharacterEntries: Map<String, List<Entry>> by lazy {
        entries.filter { it.word.length == 1 && ' ' !in it.pinyin }.groupBy { it.word }
    }

    /** A learned phrase may be promoted only when every character consumes one matching syllable. */
    fun matchesLearnedCandidate(raw: String, word: String): Boolean {
        val normalized = raw.lowercase()
        if (normalized.isEmpty() || normalized.any { it !in 'a'..'z' && it !in '2'..'9' && it != '\'' }) return false
        val characters = word.codePoints().toArray().map { String(Character.toChars(it)) }
        if (characters.isEmpty()) return false
        val readings = characters.map { character ->
            singleCharacterEntries[character].orEmpty().map { it.pinyin }.distinct()
        }
        if (readings.any { it.isEmpty() }) return false
        if ('\'' in normalized) {
            val parts = normalized.split('\'')
            return parts.size == characters.size && parts.none { it.isEmpty() } &&
                parts.indices.all { index ->
                    readings[index].any { matchesSyllable(parts[index], it, complete = true) }
                }
        }
        var offsets = setOf(0)
        for (options in readings) {
            offsets = offsets.flatMapTo(HashSet()) { offset ->
                options.mapNotNull { syllable ->
                    val end = offset + syllable.length
                    if (end <= normalized.length &&
                        matchesSyllable(normalized.substring(offset, end), syllable, complete = true)) end
                    else null
                }
            }
            if (offsets.isEmpty()) return false
        }
        return normalized.length in offsets
    }

    fun displayPreedit(raw: String): String {
        if (raw.none { it in '2'..'9' }) return raw.replace('\'', ' ')
        if ('\'' in raw) return raw.split('\'').joinToString(" ") { displayPreedit(it) }.trim()
        bestT9Words(raw)?.let { return it.joinToString(" ") { entry -> entry.pinyin } }
        val match = queryRawWithFallback(raw, 1)
        val matched = match.entries.firstOrNull()?.pinyin
        if (matched != null) {
            val typedLength = raw.dropLast(match.suffix.length).count { it in '2'..'9' || it in 'a'..'z' }
            val visible = StringBuilder()
            var letters = 0
            for (ch in matched) {
                if (letters >= typedLength) break
                if (ch in 'a'..'z') letters++
                visible.append(ch)
            }
            val prefix = visible.toString().trimEnd()
            if (match.suffix.isEmpty()) return prefix
            val tail = displayPreedit(match.suffix)
            return listOf(prefix, tail).filter { it.isNotEmpty() }.joinToString(" ")
        }
        return raw.lowercase().map { ch ->
            if (ch in '2'..'9') queryRaw(ch.toString(), 1).firstOrNull()?.compact?.firstOrNull()
                ?: "adgjmptw"[ch - '2']
            else if (ch == '\'') ' ' else ch
        }.joinToString("").trim()
    }

    /** Full T9 spellings, with the existing best segmentation first. */
    fun pinyinOptions(raw: String, limit: Int = 8): List<String> {
        val digits = raw.filter { it in '2'..'9' }
        if (digits.length != raw.length || digits.length < 8 || limit <= 0) {
            return listOf(displayPreedit(raw).filter { it in 'a'..'z' }).filter { it.isNotEmpty() }
        }

        val options = LinkedHashSet<String>()
        displayPreedit(raw).filter { it in 'a'..'z' || it == ' ' }.trim()
            .takeIf { it.isNotEmpty() }
            ?.let(options::add)
        queryT9(digits, 128)
            .asSequence()
            .filter { it.t9 == digits }
            .map { it.pinyin.filter { ch -> ch in 'a'..'z' || ch == ' ' }.trim() }
            .filter { it.isNotEmpty() }
            .forEach { spelling ->
                if (options.size < limit) options.add(spelling)
            }
        val readingsByCode = t9SyllableReadings
        val codes = readingsByCode.keys.sortedByDescending { it.length }
        val paths = ArrayList<List<String>>()
        fun visit(offset: Int, path: MutableList<String>) {
            if (paths.size >= 32) return
            if (offset == digits.length) {
                paths.add(path.toList())
                return
            }
            for (code in codes) {
                if (!digits.startsWith(code, offset)) continue
                path.add(code)
                visit(offset + code.length, path)
                path.removeAt(path.lastIndex)
            }
        }
        visit(0, ArrayList())
        val preferredPath = options.firstOrNull()?.split(' ')
            ?.map(::toT9)
            ?.takeIf { it.joinToString("") == digits }
        fun commonPrefixLength(path: List<String>): Int {
            if (preferredPath == null) return 0
            return path.zip(preferredPath).takeWhile { (left, right) -> left == right }.size
        }
        val orderedPaths = paths.distinct().sortedWith(
            compareByDescending<List<String>> { commonPrefixLength(it) }
                .thenByDescending { it.size },
        )
        val baseSpellings = orderedPaths.mapNotNull { path ->
            path.mapNotNull { code -> readingsByCode[code]?.firstOrNull() }
                .takeIf { it.size == path.size }
                ?.joinToString(" ")
        }
        baseSpellings.forEach { options.add(it) }
        for (path in orderedPaths) {
            val defaults = path.map { code -> readingsByCode[code]?.firstOrNull().orEmpty() }
            if (defaults.any { it.isEmpty() }) continue
            for (index in path.indices) {
                val alternatives = readingsByCode[path[index]].orEmpty().drop(1)
                for (alternative in alternatives) {
                    val spelling = defaults.toMutableList().apply { this[index] = alternative }.joinToString(" ")
                    options.add(spelling)
                }
            }
        }
        return options.take(limit)
    }

    private val t9SyllableReadings: Map<String, List<String>> by lazy {
        entries.asSequence().filter { ' ' !in it.pinyin }
            .sortedByDescending { it.weight }
            .groupBy { it.t9 }
            .mapValues { (_, values) -> values.map { it.compact }.distinct().take(4) }
    }

    fun syllables(): List<String> = syllableList

    fun characterReadings(): Map<String, String> {
        val readings = LinkedHashMap<String, String>()
        for (entry in entries.sortedByDescending { it.weight }) {
            if (entry.word.codePointCount(0, entry.word.length) == 1 && ' ' !in entry.pinyin) {
                readings.putIfAbsent(entry.word, entry.compact)
            }
        }
        return readings
    }

    fun prepareForInput() {
        byCompact.size
        byT9.size
        topCompactPrefixes.size
        topT9Prefixes.size
        topCompactExact.size
        topT9Exact.size
        abbreviationsByInitial.size
        twoKeyAbbreviations.size
        t9SyllableReadings.size
        syllableList.size
    }

    private fun buildPrefixTop(codeOf: (Entry) -> String): Map<String, List<Entry>> {
        val top = HashMap<String, java.util.PriorityQueue<Entry>>()
        for (entry in entries) {
            val code = codeOf(entry)
            for (length in 1..minOf(4, code.length - 1)) {
                val heap = top.getOrPut(code.substring(0, length)) {
                    java.util.PriorityQueue(compareBy<Entry> { it.weight })
                }
                if (heap.size < 48) heap.add(entry)
                else if (entry.weight > (heap.peek()?.weight ?: Int.MIN_VALUE)) {
                    heap.poll()
                    heap.add(entry)
                }
            }
        }
        return top.mapValues { (_, heap) -> heap.sortedByDescending { it.weight } }
    }

    private val syllableList: List<String> by lazy {
        val seen = LinkedHashSet<String>()
        for (entry in entries) {
            if (' ' in entry.pinyin) continue
            val compact = compactPinyin(entry.pinyin)
            if (compact.isNotEmpty()) seen.add(compact)
        }
        seen.toList()
    }

    private fun query(needle: String, limit: Int, index: java.util.NavigableMap<String, List<Entry>>): List<Entry> {
        if (needle.length <= 4 && limit <= 48) {
            val top = if (index === byT9) topT9Prefixes else topCompactPrefixes
            val exact = (if (index === byT9) topT9Exact else topCompactExact)[needle].orEmpty()
            val result = ArrayList<Entry>(limit)
            result.addAll(exact.take(limit))
            top[needle].orEmpty().take(limit - result.size).forEach(result::add)
            return result
        }
        val exact = topWeighted(index[needle].orEmpty(), limit)
        val prefix = java.util.PriorityQueue<Entry>(compareBy { it.weight })
        for ((code, values) in index.tailMap(needle, false)) {
            if (!code.startsWith(needle)) break
            for (entry in values) {
                if (prefix.size < limit) prefix.add(entry)
                else if (entry.weight > (prefix.peek()?.weight ?: Int.MIN_VALUE)) {
                    prefix.poll()
                    prefix.add(entry)
                }
            }
        }
        val result = ArrayList<Entry>(limit)
        for (entry in exact) {
            if (result.size >= limit) break
            result.add(entry)
        }
        for (entry in prefix.sortedByDescending { it.weight }) {
            if (result.size >= limit) break
            result.add(entry)
        }
        return result
    }

    private fun topWeighted(values: List<Entry>, limit: Int): List<Entry> {
        if (values.size <= limit) return values.sortedByDescending { it.weight }
        val top = java.util.PriorityQueue<Entry>(compareBy { it.weight })
        for (entry in values) {
            if (top.size < limit) top.add(entry)
            else if (entry.weight > (top.peek()?.weight ?: Int.MIN_VALUE)) {
                top.poll()
                top.add(entry)
            }
        }
        return top.sortedByDescending { it.weight }
    }

    companion object {
        private const val T9_MAP = "22233344455566677778889999"

        fun parse(text: String): PinyinDictionary {
            return parse(text.byteInputStream(StandardCharsets.UTF_8))
        }

        fun load(stream: InputStream): PinyinDictionary {
            return parse(stream)
        }

        fun load(stream: InputStream, supplement: InputStream): PinyinDictionary {
            val primary = parse(stream)
            val extra = parse(supplement)
            return PinyinDictionary(primary.entries + extra.entries)
        }

        fun load(stream: InputStream, supplement: InputStream, shared: InputStream): PinyinDictionary {
            val primary = parse(stream)
            val extra = parse(supplement)
            val common = parse(shared)
            return PinyinDictionary(primary.entries + extra.entries + common.entries)
        }

        fun compactPinyin(value: String): String {
            val builder = StringBuilder(value.length)
            for (ch in value.lowercase()) {
                if (ch in 'a'..'z') builder.append(ch)
            }
            return builder.toString()
        }

        fun toT9(letters: String): String {
            val builder = StringBuilder(letters.length)
            for (ch in compactPinyin(letters)) {
                builder.append(T9_MAP[ch - 'a'])
            }
            return builder.toString()
        }

        private fun parse(stream: InputStream): PinyinDictionary {
            val entries = ArrayList<Entry>(20000)
            BufferedReader(InputStreamReader(stream, StandardCharsets.UTF_8)).use { reader ->
                var inBody = false
                var seenDocument = false
                while (true) {
                    val line = reader.readLine() ?: break
                    val trimmed = line.trim()
                    if (!inBody) {
                        if (trimmed == "---") {
                            seenDocument = true
                            continue
                        }
                        if (seenDocument && trimmed == "...") {
                            inBody = true
                        }
                        continue
                    }
                    if (trimmed.isEmpty() || trimmed.startsWith("#")) continue
                    val parts = trimmed.split('\t')
                    if (parts.size < 2) continue
                    val word = parts[0].trim()
                    val pinyin = parts[1].trim()
                    if (word.isEmpty() || pinyin.isEmpty()) continue
                    val compact = compactPinyin(pinyin)
                    if (compact.isEmpty()) continue
                    val weight = parts.getOrNull(2)?.toIntOrNull() ?: 0
                    entries.add(Entry(word, pinyin, compact, toT9(compact), weight))
                }
            }
            require(entries.isNotEmpty()) { "pinyin dictionary is empty" }
            return PinyinDictionary(entries)
        }
    }
}
