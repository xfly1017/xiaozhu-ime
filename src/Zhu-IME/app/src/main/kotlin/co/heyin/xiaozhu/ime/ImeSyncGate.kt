package co.heyin.xiaozhu.ime

/** Clock rules for automatic dictionary sync. No network or disk access. */
internal object ImeSyncGate {
    const val INTERVAL_MS = 30L * 60L * 1000L

    fun retryWaitMs(fails: Int): Long {
        if (fails <= 0) return 0L
        val shift = (fails - 1).coerceAtMost(3)
        return minOf(INTERVAL_MS, 5L * 60L * 1000L shl shift)
    }

    fun due(now: Long, successAt: Long, attemptAt: Long, fails: Int, force: Boolean): Boolean {
        if (force) return true
        if (successAt > 0L && now - successAt < INTERVAL_MS) return false
        val wait = retryWaitMs(fails)
        return !(wait > 0L && attemptAt > 0L && now - attemptAt < wait)
    }
}
