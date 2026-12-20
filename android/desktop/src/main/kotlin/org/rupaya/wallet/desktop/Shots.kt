package org.rupaya.wallet.desktop

import org.rupaya.wallet.SpendRequest

import androidx.compose.ui.ImageComposeScene
import androidx.compose.ui.unit.Density
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import org.jetbrains.skia.EncodedImageFormat
import org.rupaya.wallet.NativeBridge
import org.rupaya.wallet.Network
import java.io.File

/**
 * Screenshots of the real app, with the real node and wallet, rendered offscreen (no window, no clicks).
 * gradle :desktop:shots --args="--datadir=D --connect=H:P --pairing=FILE --payto=ADDR --out=DIR [--look=indigo] [--mine=1] [--approve=1]"
 * Pairs if the data dir is new, then renders every page at three window sizes.
 */
fun main(args: Array<String>) {
    runBlocking { shots(args) }
    kotlin.system.exitProcess(0)
}

private suspend fun shots(args: Array<String>) {
    val opt = args.mapNotNull { a -> a.removePrefix("--").split("=", limit = 2).takeIf { it.size == 2 }?.let { it[0] to it[1] } }.toMap()
    val out = File(opt.getValue("out")).apply { mkdirs() }
    val vault = Vault(NativeBridge, File(opt.getValue("datadir")), Network.ALL.first { it.dirName == (opt["network"] ?: "regtest") })
    val m = DesktopModel(vault, opt.getValue("connect"))
    m.theme = opt["look"] ?: "indigo"
    val pass = "desktop-demo-pass"
    m.start()
    suspend fun until(what: String, ok: () -> Boolean) {
        repeat(300) { if (ok()) return; delay(200) }
        error("timed out waiting for $what (page ${m.page}, trust ${m.trust}, error ${m.error})")
    }
    suspend fun shot(name: String, w: Int = 1180, h: Int = 780) {
        delay(600) // one refresh after the page change
        val bytes = run {
            val scene = ImageComposeScene(w * 2, h * 2, Density(2f)) { App(m) }
            var t = 0L
            repeat(40) { scene.render(t); t += 50_000_000L } // 2 s of frames: the dial's turn has finished
            scene.render(t).encodeToData(EncodedImageFormat.PNG)!!.bytes.also { scene.close() }
        }
        File(out, "$name.png").writeBytes(bytes)
        println("shot $name ${w}x$h")
    }
    until("the node") { m.info != null }
    if (m.page == Page.Pair) {
        if (opt["paironly"] == "1") { delay(16_000); shot("1-pair-${vault.network.dirName}"); return } // the first screen a stranger sees
        shot("1-pair")
        run { m.pair(File(opt.getValue("pairing")).readText().trim(), pass) }
    } else {
        shot("1-unlock")
        run { m.unlock(pass) }
    }
    until("the vault") { m.page == Page.Vault && m.savings != null && m.trust == Trust.VERIFIED }
    shot("2-vault")
    shot("2-vault-small", 1024, 680)
    shot("2-vault-large", 1600, 1000)
    run { m.go(Page.Receive) }
    until("an address") { m.receive != null }
    shot("3-receive")
    run { m.go(Page.Spend) }
    shot("4-spend")
    run { m.request(opt.getValue("payto"), "2.5") }
    until("the request") { m.page is Page.Request }
    shot("5-request")
    shot("5-request-small", 1024, 680)
    if (opt["approve"] == "1") { // someone runs desktop-demo.sh approve with request.txt; the page closes the loop
        val r = m.page as Page.Request
        File(out, "request.txt").writeText(SpendRequest.encode(r.address, r.paisa))
        until("the phone's approval") { m.paidTx != null }
        shot("5-approved-waiting") // until this computer has checked that block, the page only waits
        until("this computer to check that block") { m.trust == Trust.VERIFIED && (m.info?.height ?: 0) >= (m.history.firstOrNull { it.txid == m.paidTx }?.height ?: Int.MAX_VALUE) }
        shot("5-approved")
    }
    run { m.go(Page.Node) }
    until("the peers list") { m.peers.isNotEmpty() }
    shot("6-node")
    run { m.explore(null) }
    until("the newest blocks") { m.page == Page.Explorer(null) && m.explored.second.isNotEmpty() }
    shot("8-explorer")
    val withPayment = m.history.firstOrNull { !it.incoming && it.height != null }
    run { m.explore(withPayment?.txid ?: m.info!!.height.toString()) }
    until("a block") { m.page != Page.Explorer(null) && !m.busy }
    shot("8-explorer-block")
    if (opt["mine"] == "1") { // mines for the phone until this computer finds a block
        until("the mining key") { m.canMine != null }
        run { m.mine(true) }
        until("a mined block") { (m.mining?.blocks ?: 0) > 0 }
        shot("7-mining")
        run { m.mine(false) }
        until("mining to stop") { m.mining?.on == false }
    }
    m.close()
}
