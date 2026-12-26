package co.heyin.xiaozhu.ime

import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/** Real Android dictionary behavior used as the cross-platform ordering reference. */
class SharedCoreReferenceTest {
    @Test
    fun printCandidateReference() {
        val dictionary = PinyinDictionary.load(
            File("src/main/assets/ime/aosp_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/general_pinyin.dict.yaml").inputStream(),
            File("src/main/assets/ime/shared_pinyin.dict.yaml").inputStream(),
        )
        dictionary.prepareForInput()
        for (code in listOf("ni", "hao", "nihao", "nihaoma", "zhong", "zhongguo",
            "zhuyaoshi", "zhuyaoshiyinwei", "nizaishimeya", "pengyoudehaizi",
            "shibushidacuole", "gen", "shan'gen", "ni'hao", "ni'426",
            "ni'hao'zhong'guo", "peng'9683342494", "peng'youdehaizi",
            "gg", "gangg", "ganggang", "g'gang", "g'4", "gang'4", "zhg",
            "44", "42644", "6", "9", "64", "64426", "649246", "6492462542",
            "73649683342494", "644269", "6442694664486736", "9487426436")) {
            val words = dictionary.candidates(code).take(10).map { it.word }
            assertTrue("no Android candidates for $code", words.isNotEmpty())
            println("FOCUS_REFERENCE\t$code\t${words.joinToString("\t")}")
            val details = dictionary.candidates(code).take(10).map { candidate ->
                ("${candidate.word}\u0000${candidate.suffix}\u0000${candidate.label}")
                    .toByteArray(Charsets.UTF_8).joinToString("") { byte ->
                        "%02x".format(byte.toInt() and 0xff)
                    }
            }
            println("FOCUS_DETAIL\t$code\t${details.joinToString("\t")}")
        }
        for (code in listOf("6", "9", "64", "64426", "649246", "6492462542",
            "ni'426", "nizaishimeya", "73649683342494", "999999999")) {
            println("FOCUS_PREEDIT\t$code\t${dictionary.displayPreedit(code)}")
        }
        for (code in listOf("nihao", "nihaoma", "zhongguo", "nizaishimeya",
            "6", "64", "64426", "649246", "ni'426", "peng'9683342494",
            "ni'hao", "ni'hao'zhong", "gang'4", "g'4", "zhong'")) {
            val segments = when {
                code.any { it in '2'..'9' } ->
                    com.doubao.ime.app.T9Candidates.resolvePending(code, false, dictionary.syllables())
                        .map { it.label to it.replacement }
                '\'' in code ->
                    com.doubao.ime.app.T9Candidates.resolvePending(code, true, dictionary.syllables())
                        .map { it.label to it.replacement }
                else -> dictionary.letterSegments(code)
            }
            println("FOCUS_SEGMENTS\t$code\t${segments.joinToString("\t") { "${it.first}=${it.second}" }}")
        }
    }
}
