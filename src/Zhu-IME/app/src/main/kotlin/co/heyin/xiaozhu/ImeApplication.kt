package co.heyin.xiaozhu

import android.app.Application
import co.heyin.xiaozhu.ime.ImeSync
import com.doubao.ime.app.ZhuFavoritesClient

class ImeApplication : Application() {
    override fun onCreate() {
        super.onCreate()
        ZhuFavoritesClient.setBackend(ImeFavoritesBackend())
        ImeSync.ensureScheduled(this)
    }
}
