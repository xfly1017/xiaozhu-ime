package co.heyin.xiaozhu.ime

import android.content.Context
import android.os.SystemClock
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicInteger

/** Bounded local timing history; never accepts input text or candidate words. */
internal object ImePerformance {
    private val pending = AtomicInteger()
    private val writer = Executors.newSingleThreadExecutor()

    fun record(context: Context, stage: String, length: Int, elapsedMs: Long, queueMs: Long = 0) {
        if (pending.incrementAndGet() > 128) { pending.decrementAndGet(); return }
        val time = SystemClock.elapsedRealtime()
        writer.execute {
            try {
                val file = File(context.filesDir, "ime-performance.tsv")
                if (file.length() >= 131072) {
                    val previous = File(context.filesDir, "ime-performance.previous.tsv")
                    if (!previous.exists() || previous.delete()) file.renameTo(previous)
                }
                if (file.length() < 131072) file.appendText(
                    "$time\t$stage\t$length\t$elapsedMs\t$queueMs\n", Charsets.UTF_8)
            } catch (_: java.io.IOException) {
                // Diagnostics must not interfere with typing.
            } finally { pending.decrementAndGet() }
        }
    }
}
