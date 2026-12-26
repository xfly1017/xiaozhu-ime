package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class PinyinDictionaryTest {
    private val dictionary = PinyinDictionary.parse(
        """
        # Test dictionary
        ---
        name: pinyin_simp
        version: "test"
        sort: by_weight
        ...
        的	de	1000
        你	ni	800
        好	hao	700
        你好	ni hao	900
        你在	ni zai	850
        泥	ni	100
        """.trimIndent(),
    )

    @Test
    fun letterQueryReturnsExactThenPrefix() {
        val words = dictionary.queryLetters("nihao").map { it.word }
        assertEquals(listOf("你好"), words)
        assertEquals("你", dictionary.queryLetters("ni").first().word)
    }

    @Test
    fun t9QueryMatchesNiHao() {
        val words = dictionary.queryT9("64426").map { it.word }
        assertEquals(listOf("你好"), words)
        assertTrue(dictionary.queryT9("64").map { it.word }.contains("你好"))
    }

    @Test
    fun emptyQueryIsEmpty() {
        assertTrue(dictionary.queryLetters("").isEmpty())
        assertTrue(dictionary.queryT9("1").isEmpty())
    }

    @Test
    fun mixedRawQueryMatchesNiHao() {
        val words = dictionary.queryRaw("ni'hao").map { it.word }
        assertEquals(listOf("你好"), words)
        assertEquals("你好", dictionary.queryRaw("ni'426").first().word)
    }

    @Test
    fun unfinishedNextSyllableKeepsPreviousCandidatesAndSuffix() {
        val letters = dictionary.queryRawWithFallback("nizain")
        assertEquals("你在", letters.entries.first().word)
        assertEquals("n", letters.suffix)
        val t9 = dictionary.queryRawWithFallback("649246")
        assertEquals("你在", t9.entries.first().word)
        assertEquals("6", t9.suffix)
        assertTrue(dictionary.displayPreedit("649246").isNotBlank())
    }

    @Test
    fun longCompositionKeepsCandidatesBeyondThreeUnmatchedLetters() {
        val match = dictionary.queryRawWithFallback("nizaishimeya")
        assertEquals("你在", match.entries.first().word)
        assertEquals("shimeya", match.suffix)

        val realDictionary = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
        )
        val realMatch = realDictionary.queryRawWithFallback("nizaishimeya")
        assertTrue(realMatch.entries.isNotEmpty())
        assertTrue(realMatch.suffix.isNotEmpty())
        assertTrue(realDictionary.displayPreedit("nizaishimeya").isNotBlank())
        val options = realDictionary.pinyinOptions("6492462542")
        assertTrue(options.toString(), options.indexOf("ni zai na li a") in 0 until 8)
    }

    @Test
    fun selectedPrefixLeavesOnlyUntouchedInput() {
        assertEquals("shimeya", dictionary.suffixAfterWord("nizaishimeya", "你在"))
        assertEquals("426", dictionary.suffixAfterWord("ni'426", "你"))
        assertEquals("", dictionary.suffixAfterWord("64426", "你好"))
        assertEquals(null, dictionary.suffixAfterWord("nihao", "好"))

        val realDictionary = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
        )
        assertEquals("", realDictionary.suffixAfterWord("zhuyaoshi", "主要是"))
        assertEquals("yinwei", realDictionary.suffixAfterWord("zhuyaoshiyinwei", "主要是"))
    }

    @Test
    fun confirmedLettersDoNotMatchDifferentT9Letters() {
        assertTrue(dictionary.queryRaw("no").isEmpty())
    }

    @Test
    fun syllablesIncludeNiAndHao() {
        assertTrue(dictionary.syllables().contains("ni"))
        assertTrue(dictionary.syllables().contains("hao"))
    }

    @Test
    fun preeditShowsPinyinInsteadOfT9Digits() {
        assertEquals("n", dictionary.displayPreedit("6"))
        assertEquals("ni hao", dictionary.displayPreedit("64426"))
        assertEquals("ni", dictionary.displayPreedit("ni"))
        assertEquals("ni hao", dictionary.displayPreedit("ni'426"))
        assertTrue(dictionary.displayPreedit("999999999").isNotBlank())
    }

    @Test
    fun coldStartPreviewMatchesDictionaryForCommonPrefixes() {
        val combined = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/general_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/shared_pinyin.dict.yaml").inputStream(),
        )
        val previews = File("src/main/assets/ime/t9_preview.tsv").readLines()
            .associate { line -> line.substringBefore('\t') to line.substringAfter('\t') }
        previews.keys.forEach { code ->
            assertEquals(code, combined.displayPreedit(code), previews[code])
        }
    }

    @Test
    fun sharedSupplementOffersSameProductPhrase() {
        val combined = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/general_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/shared_pinyin.dict.yaml").inputStream(),
        )
        assertTrue(combined.candidates("xiao'zhu'tong'xue").any { it.word == "小注同学" })
    }

    @Test
    fun coldStartPinyinPreviewIncludesCommonContinuousInput() {
        val previews = File("src/main/assets/ime/pinyin_candidate_preview.tsv").readLines()
            .associate { line -> line.substringBefore('\t') to line.substringAfter('\t').split(' ') }
        assertTrue(previews["nihao"].orEmpty().contains("你好"))
        assertTrue(previews["ni"].orEmpty().contains("你"))
        assertTrue(previews.keys.all { code -> code.length <= 8 && code.all { it in 'a'..'z' } })
    }

    @Test
    fun t9SpellingOptionsIncludeAlternativeFullSegmentation() {
        val phraseDictionary = PinyinDictionary.parse(listOf(
            "---", "name: test", "...", "ni\tni\t100", "zai\tzai\t100",
            "na\tna\t100", "li\tli\t100", "a\ta\t100",
            "phrase\tni zai na li a\t100",
        ).joinToString("\n"))
        assertTrue(phraseDictionary.pinyinOptions("6492462542").contains("ni zai na li a"))
    }

    @Test
    fun frequencyAloneDoesNotBuildUnconfirmedSentences() {
        val phraseDictionary = PinyinDictionary.parse(listOf(
            "---", "name: test", "...", "是不是\tshi bu shi\t1000",
            "大错\tda cuo\t900", "打错\tda cuo\t800", "了\tle\t700",
        ).joinToString("\n"))
        assertTrue(phraseDictionary.candidates("shibushidacuole").none { it.word.endsWith("错了") })
    }

    @Test
    fun confirmedSyllableRemainsTheOnlyLeftOption() {
        val phraseDictionary = PinyinDictionary.parse(listOf(
            "---", "name: test", "...", "个\tge\t100", "根\tgen\t200", "跟\tgen\t300",
        ).joinToString("\n"))
        assertEquals(listOf("gen" to "gen"), phraseDictionary.letterSegments("gen"))
        assertEquals("跟", phraseDictionary.candidates("gen").first().word)
    }

    @Test
    fun confirmedSyllableBoundaryCannotBecomeAnotherSyllable() {
        val phraseDictionary = PinyinDictionary.parse(listOf(
            "---", "name: test", "...", "上\tshang\t1000", "善\tshan\t200",
            "根\tgen\t300", "善根\tshan gen\t100", "上根\tshang en\t900",
        ).joinToString("\n"))
        assertEquals(listOf("善根"), phraseDictionary.queryRaw("shan'gen").map { it.word })
        assertEquals("善根", phraseDictionary.candidates("shan'gen").first().word)
        assertTrue(phraseDictionary.candidates("shan'gen").none { it.word == "上" || it.word == "上根" })

        val withoutPhrase = PinyinDictionary.parse(listOf(
            "---", "name: test", "...", "上\tshang\t1000", "善\tshan\t200", "根\tgen\t300",
        ).joinToString("\n"))
        assertEquals(PinyinDictionary.Candidate("善", "gen"), withoutPhrase.candidates("shan'gen").first())
        assertEquals("gen", withoutPhrase.queryRawWithFallback("shan'gen").suffix)

        val realDictionary = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
        )
        val realWords = realDictionary.candidates("shan'gen").map { it.word }
        assertTrue(realWords.contains("善"))
        assertTrue(realWords.none { it == "上" || it == "商" })
    }

    @Test
    fun learnedCandidateMustMatchAllConfirmedSyllables() {
        val realDictionary = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
        )
        assertTrue(realDictionary.matchesLearnedCandidate("zhu'shan'gen", "诸善根"))
        assertTrue(realDictionary.matchesLearnedCandidate("9487426436", "诸善根"))
        assertTrue(!realDictionary.matchesLearnedCandidate("zhu'shan'gen", "诸善更容易"))
        assertTrue(!realDictionary.matchesLearnedCandidate("9487426436", "诸善更容易"))
        assertTrue(!realDictionary.matchesLearnedCandidate("zhu'shan'gen", "诸上根"))
    }

    @Test
    fun confirmedPinyinOffersWordsBeforeSingleCharacterFallback() {
        val phrases = PinyinDictionary.parse(listOf(
            "---", "name: test", "...",
            "你\tni\t100", "好\thao\t100", "中\tzhong\t100", "国\tguo\t100",
            "你好\tni hao\t500", "中国\tzhong guo\t600",
        ).joinToString("\n"))
        val results = phrases.candidates("ni'hao'zhong'guo")
        assertEquals(PinyinDictionary.Candidate("你好", "zhong'guo"), results.first())
        assertTrue(results.contains(PinyinDictionary.Candidate("你好中国", "")))
        assertTrue(results.indexOf(PinyinDictionary.Candidate("你", "hao'zhong'guo")) > 0)
        assertEquals(PinyinDictionary.Candidate("中国", ""), phrases.candidates("zhong'guo").first())
    }

    @Test
    fun confirmedPinyinDoesNotOfferWordsBeyondTypedSyllables() {
        val phrases = PinyinDictionary.parse(listOf(
            "---", "name: test", "...",
            "你\tni\t100", "好\thao\t100", "你好\tni hao\t500",
            "你好吗\tni hao ma\t900",
        ).joinToString("\n"))
        assertTrue(phrases.candidates("ni'hao").none { it.word == "你好吗" })
    }

    @Test
    fun generalLexiconAddsPhrasesWithoutReplacingAospEntries() {
        val combined = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/general_pinyin.dict.yaml").inputStream(),
        )
        assertTrue(combined.candidates("yi'bu'fen").any { it.word == "一部分" })
        val shanGen = combined.candidates("shan'gen").map { it.word }
        assertEquals("善根", shanGen.first())
        assertTrue(shanGen.contains("山根"))
        assertTrue(combined.candidates("ni'hao").any { it.word == "你好" })
    }

    @Test
    fun continuousT9OffersCommonWordBeforeSingleCharacters() {
        val combined = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/general_pinyin.dict.yaml").inputStream(),
        )
        val digits = "73649683342494"
        val friend = PinyinDictionary.Candidate("朋友", "3342494")
        assertEquals("peng you de hai zi", combined.displayPreedit(digits))
        assertEquals(PinyinDictionary.Candidate("朋友的孩子", ""), combined.candidates(digits).first())
        assertTrue(combined.candidates(digits).contains(friend))
        assertEquals(friend, combined.candidates("peng'9683342494").first())
        assertEquals(PinyinDictionary.Candidate("朋友", "dehaizi"),
            combined.candidates("peng'youdehaizi").first())
        assertEquals("的孩子", combined.candidates(friend.suffix).first().word)
        val de = combined.candidates(friend.suffix).first { it.word == "的" }
        assertEquals("42494", de.suffix)
        assertEquals("孩子", combined.candidates(de.suffix).first().word)
    }

    @Test
    fun t9SentenceKeepsPartialChoicesAndDoesNotDiscardUnmatchedInput() {
        val phrases = PinyinDictionary.parse(listOf(
            "---", "name: test", "...",
            "你好\tni hao\t500", "中国\tzhong guo\t600", "人\tren\t100",
        ).joinToString("\n"))
        val results = phrases.candidates("6442694664486736")
        assertEquals(PinyinDictionary.Candidate("你好中国人", ""), results.first())
        assertTrue(results.contains(PinyinDictionary.Candidate("你好", "94664486736")))
        assertEquals(PinyinDictionary.Candidate("你好", ""), phrases.candidates("64426").first())
        val incomplete = phrases.candidates("644269")
        assertTrue(incomplete.contains(PinyinDictionary.Candidate("你好", "9")))
        assertTrue(incomplete.none { it.word == "你好" && it.suffix.isEmpty() })
    }

    @Test
    fun abbreviatedAndMixedSyllablesShareDictionaryWords() {
        val phrases = PinyinDictionary.parse(listOf(
            "---", "name: test", "...",
            "刚刚\tgang gang\t500", "哥哥\tge ge\t900", "公共\tgong gong\t800",
            "中国\tzhong guo\t700",
            "高\tgao\t2000",
        ).joinToString("\n"))
        assertTrue(phrases.candidates("gg").any { it.word == "刚刚" })
        assertTrue(phrases.candidates("gangg").any { it.word == "刚刚" })
        assertTrue(phrases.candidates("g'gang").any { it.word == "刚刚" })
        assertTrue(phrases.candidates("g'4").any { it.word == "刚刚" })
        assertTrue(phrases.candidates("gang'4").any { it.word == "刚刚" })
        assertTrue(phrases.candidates("44").any { it.word == "刚刚" })
        assertTrue(phrases.candidates("42644").any { it.word == "刚刚" })
        assertTrue(phrases.candidates("zhg").any { it.word == "中国" })
        assertEquals("刚刚", phrases.candidates("ganggang").first().word)
        assertEquals("哥哥", phrases.candidates("gg").first().word)
        assertEquals("刚刚", phrases.candidates("gg", selectedCount = { if (it == "刚刚") 4 else 0 }).first().word)
    }

    @Test
    fun realDictionaryFindsAbbreviatedWordsWithinCandidateLimit() {
        val combined = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/general_pinyin.dict.yaml").inputStream(),
        )
        val examples = listOf("gg", "gangg", "44", "42644")
        examples.forEach { input ->
            val words = combined.candidates(input).map { it.word }
            assertTrue("$input: $words", "刚刚" in words)
        }
    }
}
