package org.rupaya.wallet

import android.os.Bundle
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.snapshotFlow
import org.rupaya.wallet.ui.App

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val m = model(this)
        m.start()
        setContent {
            // The 24 words and the quiz never appear in screenshots or the app switcher (FLAG_SECURE).
            LaunchedEffect(Unit) {
                snapshotFlow { m.screen }.collect { s ->
                    val secret = s == Screen.Backup || s is Screen.Quiz || s == Screen.RestoreWords || s is Screen.RestorePass
                    if (secret) window.addFlags(WindowManager.LayoutParams.FLAG_SECURE)
                    else window.clearFlags(WindowManager.LayoutParams.FLAG_SECURE)
                }
            }
            // The status and navigation bars take the look's background, with dark icons on parchment.
            LaunchedEffect(m.theme) {
                val pal = org.rupaya.wallet.ui.paletteFor(m.theme)
                val light = !pal.dark
                val bg = android.graphics.Color.argb((pal.bg.alpha * 255).toInt(), (pal.bg.red * 255).toInt(), (pal.bg.green * 255).toInt(), (pal.bg.blue * 255).toInt())
                window.statusBarColor = bg
                window.navigationBarColor = bg
                @Suppress("DEPRECATION")
                window.decorView.systemUiVisibility = if (light) {
                    android.view.View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR or
                        (if (android.os.Build.VERSION.SDK_INT >= 26) android.view.View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR else 0)
                } else 0
            }
            BackHandler(enabled = m.screen != Screen.Welcome && m.screen != Screen.Home && m.screen != Screen.Unlock) { m.back() }
            App(m)
        }
    }

    companion object {
        private var shared: AppModel? = null

        /** One model per process: the node, the unlocked wallet and the screen survive the activity. */
        fun model(a: ComponentActivity): AppModel = shared ?: AppModel(
            Wallet(NativeBridge, a.applicationContext.filesDir), AndroidPrefs(a.applicationContext),
        ).also { shared = it }
    }
}
