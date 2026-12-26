package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Test

class CandidateUpdateGateTest {
    @Test fun resetDiscardsTouchAndDeferredUpdate() {
        val gate = CandidateUpdateGate()
        var value = "old"
        gate.setTouchActive(true)
        gate.submit { value = "stale" }
        gate.reset()
        gate.setTouchActive(false)
        assertEquals("old", value)
        gate.submit { value = "new" }
        assertEquals("new", value)
    }

    @Test fun queuedResultCannotCrossSessionEvenWithSameInput() {
        val gate = CandidateUpdateGate()
        var value = "same input"
        val oldResult = gate.queued { value = "old session result" }
        gate.reset()
        oldResult()
        assertEquals("same input", value)
        gate.queued { value = "new session result" }()
        assertEquals("new session result", value)
    }

    @Test fun resetDropsQueuedResultAlreadyFrozenByTouch() {
        val gate = CandidateUpdateGate()
        var applied = false
        gate.setTouchActive(true)
        gate.queued { applied = true }()
        gate.reset()
        gate.setTouchActive(false)
        assertEquals(false, applied)
    }
    @Test fun fullResultReplacesPreviewWithoutPinningShortWord() {
        val gate = CandidateUpdateGate()
        var words = listOf("今天")
        gate.submit { words = listOf("今天天气怎么样", "今天") }
        assertEquals("今天天气怎么样", words.first())
    }

    @Test fun touchSelectsVisibleWordBeforeLatestResultIsApplied() {
        val gate = CandidateUpdateGate()
        var words = listOf("几")
        gate.setTouchActive(true)
        gate.submit { words = listOf("机", "几") }
        gate.submit { words = listOf("级", "几") }
        val chosen = words.first()
        gate.setTouchActive(false)
        assertEquals("几", chosen)
        assertEquals(listOf("级", "几"), words)
    }

    @Test fun committedSelectionInvalidatesDeferredResult() {
        val gate = CandidateUpdateGate()
        var revision = 1
        var words = listOf("几")
        gate.setTouchActive(true)
        gate.submit { if (revision == 1) words = listOf("级", "几") }
        revision++
        words = emptyList()
        gate.setTouchActive(false)
        assertEquals(emptyList<String>(), words)
    }
}
