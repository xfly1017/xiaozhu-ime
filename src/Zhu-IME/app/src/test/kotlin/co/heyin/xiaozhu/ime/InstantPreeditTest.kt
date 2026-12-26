package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Test

class InstantPreeditTest {
    @Test fun candidateReadingFollowsRankedWordAndPreservesTailAndConfirmedSyllables() {
        val dictionary = PinyinDictionary(listOf(
            PinyinDictionary.Entry("时钟", "shi zhong", "shizhong", "74494664", 10000),
            PinyinDictionary.Entry("师兄", "shi xiong", "shixiong", "74494664", 100),
            PinyinDictionary.Entry("你好", "ni hao", "nihao", "64426", 100),
            PinyinDictionary.Entry("师", "shi", "shi", "744", 100),
            PinyinDictionary.Entry("兄", "xiong", "xiong", "94664", 100)
        ))
        assertEquals("shi zhong", dictionary.instantPreedit("74494664"))
        assertEquals("shi xiong", dictionary.candidatePreedit("74494664", PinyinDictionary.Candidate("师兄", "")))
        assertEquals("shi zhong", dictionary.candidatePreedit("74494664", PinyinDictionary.Candidate("时钟", "")))
        assertEquals("shi xiong ni hao", dictionary.candidatePreedit("7449466464426", PinyinDictionary.Candidate("师兄", "64426")))
        assertEquals("shi xiong", dictionary.candidatePreedit("shi'94664", PinyinDictionary.Candidate("师兄", "")))
        org.junit.Assert.assertNull(dictionary.candidatePreedit("shi'zhong", PinyinDictionary.Candidate("师兄", "")))
        org.junit.Assert.assertNull(dictionary.candidatePreedit("7449'4664", PinyinDictionary.Candidate("师兄", "")))
        org.junit.Assert.assertNull(dictionary.candidatePreedit("74494664", PinyinDictionary.Candidate("你好", "")))
        org.junit.Assert.assertNull(dictionary.candidatePreedit("74494664", PinyinDictionary.Candidate("师兄", "99")))
    }

    @Test fun completeWordPathWinsOverHigherFrequencyUnfinishedWord() {
        val dictionary = PinyinDictionary(listOf(
            PinyinDictionary.Entry("甲", "jin tian", "jintian", "5468426", 100),
            PinyinDictionary.Entry("乙", "jin tiao ma", "jintiaoma", "546842662", 10000000)
        ))
        assertEquals("jin tian", dictionary.instantPreedit("5468426"))
        assertEquals("甲", dictionary.instantCandidates("5468426").first().word)
        assertEquals(PinyinDictionary.Candidate("甲", "74"), dictionary.instantCandidates("546842674").first())
    }
    @Test fun coldSyllableIndexCoversEveryPrefixWithoutPlaceholdersOrLostKeys() {
        val entries = java.io.File("src/main/assets/ime/t9_syllable_preview.tsv").readLines().map { line ->
            val parts = line.split('\t')
            PinyinDictionary.Entry(parts[1], parts[1], parts[1], parts[0], parts[2].toInt())
        }
        val dictionary = PinyinDictionary(entries)
        val mapping = "22233344455566677778889999"
        for (code in listOf("644269466448673649683342494", "546842674494647454")) {
            for (length in 1..code.length) {
                val expected = code.take(length)
                val shown = dictionary.instantPreedit(expected)
                assertEquals(expected, shown.filter { it in 'a'..'z' }.map { mapping[it - 'a'] }.joinToString(""))
                org.junit.Assert.assertTrue(shown.none { it.isDigit() || it == '…' })
            }
        }
    }
    @Test fun packagedDictionaryPreviewTiming() {
        val root = java.io.File("src/main/assets/ime")
        val began = System.nanoTime()
        val dictionary = PinyinDictionary.load(
            java.io.File(root, "aosp_pinyin.dict.yaml").inputStream(),
            java.io.File(root, "general_pinyin.dict.yaml").inputStream(),
            java.io.File(root, "shared_pinyin.dict.yaml").inputStream())
        val loadMs = (System.nanoTime() - began) / 1_000_000
        assertEquals("今天", dictionary.instantCandidates("5468426").first().word)
        val previews = java.io.File(root, "t9_candidate_preview.tsv").readLines().associate {
            val fields = it.split('\t', limit = 2)
            fields[0] to fields[1].split(' ')
        }
        org.junit.Assert.assertTrue("今天" in previews.getValue("5468426"))
        assertEquals("jin tian", dictionary.instantPreedit("5468426"))
        val code = "644269466448673649683342494"
        val samples = ArrayList<Long>()
        repeat(20) {
            for (length in 1..code.length) {
                val started = System.nanoTime()
                val shown = dictionary.instantPreedit(code.take(length))
                samples.add((System.nanoTime() - started) / 1000)
                org.junit.Assert.assertTrue(shown.isNotEmpty() && shown.none { it.isDigit() || it == '…' })
            }
        }
        samples.sort()
        println("instantPreedit desktop loadMs=$loadMs n=${samples.size} p95us=${samples[samples.size * 95 / 100]} maxUs=${samples.last()}")
    }
    @Test fun dictionaryWordsAndIncompleteTailUseRealReadings() {
        val dictionary = PinyinDictionary(listOf(
            PinyinDictionary.Entry("你好", "ni hao", "nihao", "64426", 10000),
            PinyinDictionary.Entry("中国", "zhong guo", "zhongguo", "94664486", 10000)
        ))
        assertEquals("ni hao zhong guo", dictionary.instantPreedit("6442694664486"))
        assertEquals("ni hao zh", dictionary.instantPreedit("6442694"))
        assertEquals("ni hao zhong", dictionary.instantPreedit("64426'94664"))
    }
}
