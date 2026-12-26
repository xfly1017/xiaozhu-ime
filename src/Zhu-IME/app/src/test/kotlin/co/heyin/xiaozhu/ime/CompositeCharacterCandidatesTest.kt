package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class CompositeCharacterCandidatesTest {
    @Test fun recognizesExplicitThreePartDescriptions() {
        val match = CompositeCharacterCandidates.match("sangeniu")
        assertEquals("三个牛", match?.description)
        assertEquals("犇", match?.character)
        assertEquals("犇（bēn）", match?.let(CompositeCharacterCandidates::label))
        assertEquals("森", CompositeCharacterCandidates.match("san'ge'mu")?.character)
    }

    @Test fun leavesUnknownOrPartialInputAlone() {
        assertNull(CompositeCharacterCandidates.match("sange"))
        assertNull(CompositeCharacterCandidates.match("sangehua"))
        assertNull(CompositeCharacterCandidates.match("sangeniuhao"))
        assertNull(CompositeCharacterCandidates.match("72643648"))
    }
}
