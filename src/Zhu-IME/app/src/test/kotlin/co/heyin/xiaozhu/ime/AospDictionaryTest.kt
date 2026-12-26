package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.util.concurrent.TimeUnit

class AospDictionaryTest {
    private val dictionary by lazy {
        PinyinDictionary.load(File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream())
    }

    @Test
    fun longInputKeepsSelectablePrefixesWithoutFragmentedGarbage() {
        val raw = PinyinDictionary.toT9("changjuzhengnian")
        val candidates = dictionary.candidates(raw)
        assertTrue(candidates.toString(), candidates.any { it.suffix.isNotEmpty() })
        assertTrue(candidates.toString(), candidates.none { it.word.contains("比啊你") })
    }

    @Test
    fun eachPrefixHasAVisibleCandidate() {
        val raw = PinyinDictionary.toT9("changjuzhengnian")
        var slowestMs = 0L
        for (end in 1..raw.length) {
            val prefix = raw.substring(0, end)
            val started = System.nanoTime()
            assertTrue(prefix, dictionary.candidates(prefix).isNotEmpty())
            assertTrue(prefix, dictionary.displayPreedit(prefix).isNotEmpty())
            slowestMs = maxOf(slowestMs, TimeUnit.NANOSECONDS.toMillis(System.nanoTime() - started))
        }
        println("AOSP prefix slowest desktop JVM ms: $slowestMs")
    }

    @Test
    fun exactWordSelectionPreservesUntouchedTail() {
        val raw = PinyinDictionary.toT9("nihao") + PinyinDictionary.toT9("zhongguo")
        assertEquals(PinyinDictionary.toT9("zhongguo"), dictionary.suffixAfterWord(raw, "你好"))
    }

    @Test
    fun juAfterSelectingChangIncludesJuAndLetterSegment() {
        val raw = "juzhengnian"
        assertTrue(dictionary.candidates(raw).any { it.word == "具" && it.suffix == "zhengnian" })
        assertTrue(dictionary.letterSegments(raw).any { it.first == "ju" && it.second == "ju'zhengnian" })
    }

    @Test
    fun knownWordsRemainSelectableWithoutInventingAFullSentence() {
        val first = dictionary.candidates("nihaozhongguo").firstOrNull { it.word == "你好" }
        assertEquals("zhongguo", first?.suffix)
        assertTrue(dictionary.candidates(first!!.suffix).any { it.word == "中国" })
    }

    @Test
    fun woYiSuoXiuCanBeSelectedOnePartAtATime() {
        val choices = listOf("我", "以", "所", "修")
        var remaining = "woyisuoxiu"
        for (choice in choices) {
            val candidate = dictionary.candidates(remaining).firstOrNull { it.word == choice }
            assertTrue("$remaining needs $choice", candidate != null)
            remaining = candidate!!.suffix
        }
        assertEquals("", remaining)
    }

    @Test
    fun sampledDictionaryCodesKeepEveryTypedPrefixUsable() {
        val corpus = File("src/main/assets/ime/aosp_pinyin.dict.yaml").readLines()
            .asSequence().filter { '\t' in it }
            .map { it.split('\t') }
            .filter { it.size >= 3 && it[2].toIntOrNull()?.let { weight -> weight >= 100_000 } == true }
            .map { PinyinDictionary.compactPinyin(it[1]) }
            .filter { it.length in 4..12 }
            .distinct().take(24).toList()
        assertTrue(corpus.size >= 20)
        for (letters in corpus) {
            for (code in listOf(letters, PinyinDictionary.toT9(letters))) {
                for (length in 1..code.length) {
                    val candidates = dictionary.candidates(code.take(length))
                    assertTrue("$code/$length", candidates.isNotEmpty())
                    assertTrue("$code/$length", candidates.size <= 48)
                    assertTrue("$code/$length", candidates.none { it.word.isBlank() })
                }
            }
        }
    }
}
