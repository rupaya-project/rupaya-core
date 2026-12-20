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
import kotlin.system.exitProcess

/**
 * The desktop wallet: a full node on this computer and a watch-only savings vault. Arguments:
 * --datadir=DIR (default ~/.rupaya-desktop), --connect=HOST:PORT (a peer), --network=regtest|testnet,
 * --selftest[=LOGFILE] (check the native core without a window, see selfTest; exit 0 when it works).
 */
@OptIn(ExperimentalComposeUiApi::class)
fun main(args: Array<String>) {
    args.firstOrNull { it == "--selftest" || it.startsWith("--selftest=") }?.let { exitProcess(selfTest(it.substringAfter('=', ""))) }
    val opt = args.mapNotNull { a -> a.removePrefix("--").split("=", limit = 2).takeIf { it.size == 2 }?.let { it[0] to it[1] } }.toMap()
    val home = File(opt["datadir"] ?: File(System.getProperty("user.home"), ".rupaya-desktop").path)
    val chosen = File(home, "network")
    val network = Network.named(opt["network"] ?: chosen.takeIf { it.exists() }?.readText()?.trim() ?: "testnet") // the phone's default
    // A peer given once is kept per network, so switching away and back finds it again.
    val peerFile = File(home, "peer.${network.dirName}")
    opt["connect"]?.let { home.mkdirs(); peerFile.writeText(it) }
    val peer = opt["connect"] ?: peerFile.takeIf { it.exists() }?.readText()?.trim() ?: network.defaultPeer.replace("10.0.2.2", "127.0.0.1")
    val vault = Vault(NativeBridge, home, network)
    val model = DesktopModel(vault, peer)
    model.usePeer = { p -> home.mkdirs(); peerFile.writeText(p.trim()); model.switchTo(network) }
    model.switchTo = { net ->
        home.mkdirs(); chosen.writeText(net.dirName)
        val me = ProcessHandle.current().info()
        val cmd = me.command().orElse(null)
        if (cmd != null) {
            val keep = relaunchArgs(me.arguments().orElse(emptyArray()).toList())
            // Start the new run before closing this one: if it cannot start, this window stays and says so.
            runCatching { ProcessBuilder(listOf(cmd) + keep).redirectErrorStream(true).redirectOutput(File(home, "app.log")).start() } // not our stdout: it closes when we exit
                .onSuccess { model.close(); exitProcess(0) }
                .onFailure { model.notice = "Could not reopen on ${net.dirName} (${it.message}). Saved: it opens on ${net.dirName} next time." }
        } else model.notice = "Saved. Open the app again to use ${net.dirName}."
    }
    model.start()
    Runtime.getRuntime().addShutdownHook(Thread { runCatching { vault.node.stopMining(); vault.stopNode() } }) // Ctrl-C, kill: stop the node first
    application {
        val size = rememberWindowState(size = DpSize(1180.dp, 780.dp))
        var generation by remember { mutableStateOf(0) }
        // A page that throws would close the whole app: instead the window is drawn again on a safe page.
        val recover = WindowExceptionHandlerFactory { WindowExceptionHandler { e -> model.recover(e); generation++ } }
        key(generation) {
            CompositionLocalProvider(LocalWindowExceptionHandlerFactory provides recover) {
                Window(onCloseRequest = { model.close(); exitApplication() }, title = listOfNotNull("Rupaya", System.getProperty("rupx.version")).joinToString(" ") + " — developer preview", state = size) { App(model) }
            }
        }
    }
}

/**
 * What the release workflow runs on each packaged app: librupx and libqrencode load (a QR code), a regtest
 * node starts in a temporary folder and answers over its RPC socket, a wallet is made and saved twice (OS
 * randomness, atomic file replace), and the node stops. Returns the exit code.
 */
fun selfTest(logFile: String): Int {
    // Each line goes to the file at once: if a step hangs, the log shows which one.
    fun say(s: String) { println(s); if (logFile.isNotEmpty()) runCatching { File(logFile).appendText(s + "\n") } }
    if (logFile.isNotEmpty()) runCatching { File(logFile).writeText("") }
    val tmp = java.nio.file.Files.createTempDirectory("rupx-selftest").toFile()
    val base = listOf("-regtest", "-datadir=${tmp.path}")
    var ok = false
    try {
        val qr = NativeBridge.qr("rupx:selftest")
        say("qr: ${qr?.width ?: "none"} modules wide")
        check(qr != null && qr.width > 0) { "no QR code" }
        check(NativeBridge.startNode(base + "-nolisten")) { "the node did not start" }
        val info = (1..300).firstNotNullOfOrNull { NativeBridge.call(base + "getinfo").takeIf { "\"result\"" in it } ?: run { Thread.sleep(100); null } }
        say("getinfo: ${info?.trim()}")
        checkNotNull(info) { "no answer over the RPC socket" }
        val pass = "selftest"
        check("\"error\"" !in NativeBridge.call(base + listOf("wallet", "create"), pass)) { "wallet create failed" }
        // Each savings address is saved before it is shown, so two different ones mean the file was replaced and reread.
        val (a1, a2) = List(2) { NativeBridge.call(base + listOf("wallet", "savingsaddress"), pass).trim().also { say("savings address: $it") } }
        check("\"address\"" in a1 && "\"address\"" in a2 && a1 != a2) { "the wallet was not saved and reopened" }
        ok = true
    } catch (e: Throwable) {
        say("selftest failed: $e")
    } finally {
        runCatching { NativeBridge.call(base + "stop") }
        repeat(100) { if (NativeBridge.nodeRunning()) Thread.sleep(100) }
        say(if (ok) "selftest ok (rupx ${System.getProperty("rupx.version")}, ${System.getProperty("os.name")} ${System.getProperty("os.arch")})" else "selftest FAILED")
        tmp.deleteRecursively()
    }
    return if (ok) 0 else 1
}

/** The same command line without the network and peer, which the new run reads from its saved files. */
fun relaunchArgs(args: List<String>) = args.filterNot { it.startsWith("--network=") || it.startsWith("--connect=") }
