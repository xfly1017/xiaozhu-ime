package co.heyin.xiaozhu.ime

import com.doubao.ime.app.T9Candidates
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class T9CandidatesTest {
    @Test
    fun pendingNiHaoKeepsTail() {
        val syllables = listOf("ni", "hao", "wo", "de")
        val choices = T9Candidates.resolvePending("64426", false, syllables)
        val ni = choices.first { it.label == "ni" }
        assertEquals("ni'426", ni.replacement)
        assertTrue(choices.any { it.label == "n" })
    }

    @Test
    fun overlappingMinAndNinRemainAvailable() {
        val syllables = listOf("ming", "ning", "min", "nin", "mi", "ni")
        val choices = T9Candidates.resolvePending("646", false, syllables)
        assertEquals("min", choices.first { it.label == "min" }.replacement)
        assertEquals("nin", choices.first { it.label == "nin" }.replacement)
    }

    @Test
    fun expandedChoicesKeepSuoAfterWoYi() {
        val syllables = listOf("shi", "ri", "si", "suo", "wo", "yi", "xiu")
        val choices = T9Candidates.resolvePending("wo'yi'786948", false, syllables)
        assertTrue(choices.any { it.label == "suo" && it.replacement == "wo'yi'suo'948" })
    }

    @Test
    fun shanGenRetainsAlternativeFinalSyllables() {
        val syllables = listOf("shan", "gen", "ge", "he")
        val choices = T9Candidates.resolvePending("shan'436", false, syllables)
        assertTrue(choices.any { it.label == "gen" && it.replacement == "shan'gen" })
        assertTrue(choices.any { it.label == "ge" && it.replacement == "shan'ge'6" })
        assertTrue(choices.any { it.label == "he" && it.replacement == "shan'he'6" })
    }

    @Test
    fun confirmedPrefixRetainsFinalSyllableAlternatives() {
        val syllables = listOf("xiu", "zhu", "shan", "gen", "hen", "ge", "he")
        val choices = T9Candidates.resolvePending("zhu'shan'gen", true, syllables)
        assertEquals("zhu'shan'gen", choices.first { it.label == "gen" }.replacement)
        assertTrue(choices.any { it.label == "hen" && it.replacement == "zhu'shan'hen" })
        assertTrue(choices.any { it.label == "ge" && it.replacement == "zhu'shan'ge'6" })
        assertTrue(choices.any { it.label == "he" && it.replacement == "zhu'shan'he'6" })
    }
}
