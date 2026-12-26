package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Test

class T9InstantPreeditTest {
    @Test
    fun unresolvedLongCodeUsesLetterPreviewInsteadOfRawDigits() {
        val previews = mapOf("9349" to "wei z", "4" to "h", "6" to "n")
        assertEquals("…", T9InstantPreedit.display("934946", previews))
        assertEquals("wei z", T9InstantPreedit.display("9349", previews))
    }

    @Test
    fun continuousAndConfirmedSyllablesNeverFlashRawDigits() {
        val previews = mapOf("64" to "ni", "426" to "hao", "6" to "n")
        assertEquals("…", T9InstantPreedit.display("6442664", previews))
        assertEquals("… ni", T9InstantPreedit.display("64426'64", previews))
        for (end in 1..7) {
            org.junit.Assert.assertFalse(T9InstantPreedit.display("6442664".take(end), previews).any { it.isDigit() })
        }
    }
}
