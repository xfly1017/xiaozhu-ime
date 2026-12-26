package co.heyin.xiaozhu.ime

import android.app.job.JobParameters
import android.app.job.JobService

/** Periodic, deferrable dictionary sync. The system may delay it for sleep, battery, or network. */
class ImeSyncJob : JobService() {
    override fun onStartJob(params: JobParameters): Boolean {
        ImeSync.catchUp(this) { jobFinished(params, false) }
        return true
    }

    override fun onStopJob(params: JobParameters): Boolean = false
}
