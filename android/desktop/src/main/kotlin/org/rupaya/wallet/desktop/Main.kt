package org.rupaya.wallet.desktop

import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.window.LocalWindowExceptionHandlerFactory
import androidx.compose.ui.window.WindowExceptionHandler
import androidx.compose.ui.window.WindowExceptionHandlerFactory
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Window
import androidx.compose.ui.window.application
import androidx.compose.ui.window.rememberWindowState
import org.rupaya.wallet.NativeBridge
import org.rupaya.wallet.Network
import java.io.File

/**
 * The desktop wallet: a full node on this computer and a watch-only savings vault. Arguments:
 * --datadir=DIR (default ~/.rupaya-desktop), --connect=HOST:PORT (a peer), --network=regtest|testnet.
 */
@OptIn(ExperimentalComposeUiApi::class)
fun main(args: Array<String>) {
    val opt = args.mapNotNull { a -> a.removePrefix("--").split("=", limit = 2).takeIf { it.size == 2 }?.let { it[0] to it[1] } }.toMap()
    val home = File(opt["datadir"] ?: File(System.getProperty("user.home"), ".rupaya-desktop").path)
    val network = Network.named(opt["network"] ?: "regtest")
    val vault = Vault(NativeBridge, home, network)
    val model = DesktopModel(vault, opt["connect"] ?: network.defaultPeer.replace("10.0.2.2", "127.0.0.1"))
    model.start()
    Runtime.getRuntime().addShutdownHook(Thread { runCatching { vault.node.stopMining(); vault.stopNode() } }) // Ctrl-C, kill: stop the node first
    application {
        val size = rememberWindowState(size = DpSize(1180.dp, 780.dp))
        var generation by remember { mutableStateOf(0) }
        // A page that throws would close the whole app: instead the window is drawn again on a safe page.
        val recover = WindowExceptionHandlerFactory { WindowExceptionHandler { e -> model.recover(e); generation++ } }
        key(generation) {
            CompositionLocalProvider(LocalWindowExceptionHandlerFactory provides recover) {
                Window(onCloseRequest = { model.close(); exitApplication() }, title = "Rupaya", state = size) { App(model) }
            }
        }
    }
}
