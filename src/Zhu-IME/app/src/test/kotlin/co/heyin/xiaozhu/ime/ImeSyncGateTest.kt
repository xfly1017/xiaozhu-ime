package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ImeSyncGateTest {
    private val interval = ImeSyncGate.INTERVAL_MS

    @Test
    fun skipsUntilThirtyMinutesAfterSuccess() {
        val success = 1_000_000L
        assertFalse(ImeSyncGate.due(success + interval - 1, success, success, 0, false))
        assertTrue(ImeSyncGate.due(success + interval, success, success, 0, false))
    }

    @Test
    fun manualSyncBypassesTheInterval() {
        assertTrue(ImeSyncGate.due(10L, 10L, 10L, 4, true))
    }

    @Test
    fun failureBackoffIsFiveThenDoublesToThirty() {
        assertEquals(0L, ImeSyncGate.retryWaitMs(0))
        assertEquals(5L * 60_000L, ImeSyncGate.retryWaitMs(1))
        assertEquals(10L * 60_000L, ImeSyncGate.retryWaitMs(2))
        assertEquals(20L * 60_000L, ImeSyncGate.retryWaitMs(3))
        assertEquals(interval, ImeSyncGate.retryWaitMs(4))
        assertEquals(interval, ImeSyncGate.retryWaitMs(6))
        val attempt = 5_000_000L
        assertFalse(ImeSyncGate.due(attempt + 5L * 60_000L - 1, 0L, attempt, 1, false))
        assertTrue(ImeSyncGate.due(attempt + 5L * 60_000L, 0L, attempt, 1, false))
        assertFalse(ImeSyncGate.due(attempt + interval - 1, 0L, attempt, 4, false))
        assertTrue(ImeSyncGate.due(attempt + interval, 0L, attempt, 4, false))
    }

    @Test
    fun recentSuccessStillBlocksAfterAFailureClock() {
        val now = 9_000_000L
        assertFalse(ImeSyncGate.due(now, now - 60_000L, now - interval, 1, false))
    }
}
