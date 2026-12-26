package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Test

class CandidateTextTest {
    @Test
    fun nativeCandidateDoesNotRepeatSelectedPrefix() {
        assertEquals("你在哪里啊", CandidateText.merge("你在", "你在哪里啊"))
        assertEquals("你在在哪里啊", CandidateText.merge("你在", "在哪里啊"))
        assertEquals("你好世界", CandidateText.merge("你好", "世界"))
        assertEquals("看看", CandidateText.merge("看", "看"))
    }
}
