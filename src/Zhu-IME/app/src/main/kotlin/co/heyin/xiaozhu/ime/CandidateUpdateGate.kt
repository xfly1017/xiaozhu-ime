package co.heyin.xiaozhu.ime

/** Main-thread gate: preserve the touched snapshot without changing engine ranking. */
internal class CandidateUpdateGate {
    private var touching = false
    private var pending: (() -> Unit)? = null
    @Volatile private var generation = 0L

    fun reset() {
        generation++
        touching = false
        pending = null
    }

    fun queued(update: () -> Unit): () -> Unit {
        val expected = generation
        return { if (expected == generation) submit {
            if (expected == generation) update()
        } }
    }

    fun submit(update: () -> Unit) {
        if (touching) pending = update else update()
    }

    fun setTouchActive(active: Boolean) {
        touching = active
        if (!active) {
            val update = pending
            pending = null
            update?.invoke()
        }
    }
}
