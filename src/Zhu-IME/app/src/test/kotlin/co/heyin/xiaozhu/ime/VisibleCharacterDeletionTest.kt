package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Test

class VisibleCharacterDeletionTest {
    @Test fun deletesOneVisibleUnicodeCharacter() {
        for (value in listOf("你", "😀", "✌️", "👍🏽", "👩‍💻", "🇨🇳", "1️⃣")) {
            assertEquals(value, value.length, VisibleCharacterDeletion.utf16Length("前$value"))
        }
        assertEquals(1, VisibleCharacterDeletion.utf16Length("前a"))
    }
}
