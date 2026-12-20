package org.rupaya.wallet

import android.os.Bundle
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.snapshotFlow
import kotlinx.coroutines.launch
import org.rupaya.wallet.ui.App

class MainActivity : ComponentActivity() {
    /** Debug builds only, and only after `adb shell run-as org.rupaya.wallet touch files/allow-capture`: lets a
     *  reviewer screenshot the backup screens. A release build is not debuggable, so this is always false there. */
    private fun reviewCapture() = (applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0 &&
        java.io.File(filesDir, "allow-capture").exists()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val m = model(this)
        m.start()
        NodeService.start(this)
        setContent {
            // Ask to notify once the wallet is open, when "coins received" means something (Android 13+).
            LaunchedEffect(m.screen == Screen.Home) {
                if (m.screen == Screen.Home && android.os.Build.VERSION.SDK_INT >= 33 && !askedNotify &&
                    checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != android.content.pm.PackageManager.PERMISSION_GRANTED) {
                    askedNotify = true
                    requestPermissions(arrayOf(android.Manifest.permission.POST_NOTIFICATIONS), 1)
                }
            }
            // The 24 words and the quiz never appear in screenshots or the app switcher (FLAG_SECURE).
            LaunchedEffect(Unit) {
                snapshotFlow { m.screen }.collect { s ->
                    val secret = (s == Screen.Backup || s is Screen.Quiz || s == Screen.RestoreWords || s is Screen.RestorePass) &&
                        !reviewCapture()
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

    /** Opened again after the notification's Stop: node and service come back. */
    override fun onStart() {
        super.onStart()
        val m = shared ?: return
        m.opened() // the user sees the app: the block count starts again
        // Started now, while in front: after the suspend below the user may have left, and
        // Android 12+ refuses a foreground service started from the background.
        runCatching { NodeService.start(this) }
        m.background?.launch { m.resumeNode() }
    }

    companion object {
        private var askedNotify = false
        /** The process's one model; NodeService drives it in the background. */
        var shared: AppModel? = null
            private set

        /** One model per process: the node, the unlocked wallet and the screen survive the activity. */
        fun model(a: ComponentActivity): AppModel = shared ?: run {
            val ctx = a.applicationContext
            val prefs = AndroidPrefs(ctx)
            val net = Network.named(prefs.network)
            AppModel(
                Wallet(NativeBridge, ctx.filesDir, net), prefs,
                mnemonic = Mnemonic(a.assets.open("bip39_english.txt").bufferedReader().readLines()),
                power = { power(ctx) },
                background = kotlinx.coroutines.CoroutineScope(kotlinx.coroutines.SupervisorJob() + kotlinx.coroutines.Dispatchers.Main),
                onNotes = { NodeService.post(ctx, it) },
                conditions = { NodeService.conditions(ctx, net, prefs.letConnect) },
            )
        }.also { shared = it }

        /** The sticky battery broadcast: plugged in, level, temperature (tenths of °C). */
        fun power(ctx: android.content.Context): PowerState? {
            val i = ctx.registerReceiver(null, android.content.IntentFilter(android.content.Intent.ACTION_BATTERY_CHANGED)) ?: return null
            val level = i.getIntExtra(android.os.BatteryManager.EXTRA_LEVEL, -1)
            val scale = i.getIntExtra(android.os.BatteryManager.EXTRA_SCALE, 100)
            return PowerState(
                plugged = i.getIntExtra(android.os.BatteryManager.EXTRA_PLUGGED, 0) != 0,
                level = if (level < 0 || scale <= 0) 0 else level * 100 / scale,
                tempC = i.getIntExtra(android.os.BatteryManager.EXTRA_TEMPERATURE, 0) / 10.0,
            )
        }
    }
}
