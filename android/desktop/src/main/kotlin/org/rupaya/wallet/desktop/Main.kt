package org.rupaya.wallet.desktop

import androidx.compose.ui.unit.DpSize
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
fun main(args: Array<String>) {
    val opt = args.mapNotNull { a -> a.removePrefix("--").split("=", limit = 2).takeIf { it.size == 2 }?.let { it[0] to it[1] } }.toMap()
    val home = File(opt["datadir"] ?: File(System.getProperty("user.home"), ".rupaya-desktop").path)
    val network = Network.named(opt["network"] ?: "regtest")
    val vault = Vault(NativeBridge, home, network)
    val model = DesktopModel(vault, opt["connect"] ?: network.defaultPeer.replace("10.0.2.2", "127.0.0.1"))
    model.start()
    Runtime.getRuntime().addShutdownHook(Thread { runCatching { vault.node.stopMining(); vault.stopNode() } }) // Ctrl-C, kill: stop the node first
    application {
        Window(
            onCloseRequest = { model.close(); exitApplication() },
            title = "Rupaya",
            state = rememberWindowState(size = DpSize(1180.dp, 780.dp)),
        ) { App(model) }
    }
}
