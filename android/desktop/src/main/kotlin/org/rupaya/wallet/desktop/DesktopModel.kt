package org.rupaya.wallet.desktop

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.rupaya.wallet.NodeInfo
import org.rupaya.wallet.Payment
import org.rupaya.wallet.WalletError

sealed interface Page {
    data object Pair : Page
    data object Unlock : Page
    data object Vault : Page
    data object Receive : Page
    data object Spend : Page
    /** The spend request on screen for the phone to approve; `seen` is the history when it was made. */
    data class Request(val address: String, val paisa: Long, val seen: Set<String> = emptySet()) : Page
    data object Node : Page
    /** The block explorer: the newest blocks when query is null, else one block (by height, hash or txid). */
    data class Explorer(val query: String? = null) : Page
}

/** Trust is earned in steps, and the screen says which step it is on. */
enum class Trust { STARTING, CONNECTING, CATCHING_UP, VERIFIED }

/** "Verified" only when this computer's node has every block it knows a header for, and a peer to hear of new ones. */
fun trustOf(info: NodeInfo?): Trust = when {
    info == null -> Trust.STARTING
    info.peers == 0 && info.headers == 0 -> Trust.CONNECTING
    info.headers == 0 -> Trust.CATCHING_UP // a peer, but no headers from it yet: nothing is checked
    info.height < info.headers -> Trust.CATCHING_UP
    info.peers == 0 -> Trust.CONNECTING
    else -> Trust.VERIFIED
}

/**
 * The payment the phone made for a request: a new payment out of savings of at least the amount asked
 * (the phone adds the fee). Null while the phone has not approved it or no block holds it yet.
 */
fun approvedFor(r: Page.Request, history: List<Payment>): Payment? =
    history.firstOrNull { !it.incoming && it.txid !in r.seen && it.amount >= r.paisa && it.height != null }

/**
 * An address a savings spend can pay: this network's prefix and one key's length. A silent-payment address
 * carries two keys (about twice as long), and savings cannot pay one, so the phone would refuse the request.
 * The node checks the address fully; this only stops a request the phone must turn down.
 */
/** No one to talk to (no public network yet, or no practice chain running here): say so instead of letting a stranger wait forever. */
fun nothingToJoin(info: org.rupaya.wallet.NodeInfo?): Boolean = info != null && info.peers == 0

fun requestAddressOk(a: String, net: org.rupaya.wallet.Network): Boolean {
    val hrp = when (net) { org.rupaya.wallet.Network.MAINNET -> "rupx"; org.rupaya.wallet.Network.TESTNET -> "trupx"; else -> "rrupx" }
    return Regex("^${hrp}1[a-z0-9]{20,80}$").matches(a)
}

/**
 * The explorer's view of the candidate payment pays the request: an output to its address of exactly its amount.
 * The wallet history alone only says "savings went out", not to whom.
 */
fun paysRequest(rows: List<org.json.JSONObject>, txid: String, r: Page.Request): Boolean =
    rows.filter { it.optString("txid") == txid }.any { tx ->
        val outs = tx.optJSONArray("outputs") ?: return@any false
        (0 until outs.length()).map { outs.getJSONObject(it) }
            .any { it.optString("to") == r.address && org.rupaya.wallet.Amount.parse(it.optString("amount")) == r.paisa }
    }

/** Screen state and the calls behind it. Native calls run on `io`, never on the UI thread. */
class DesktopModel(
    private val vault: Vault,
    private val peerAddr: String,
    private val io: CoroutineDispatcher = Dispatchers.IO,
    // Compose state is safe to write from any thread (snapshots), so no Swing main dispatcher is needed.
    private val scope: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Default),
) {
    var page: Page by mutableStateOf(if (vault.paired()) Page.Unlock else Page.Pair)
    var info: NodeInfo? by mutableStateOf(null)
    var savings: Savings? by mutableStateOf(null)
    var history: List<Payment> by mutableStateOf(emptyList())
    var receive: String? by mutableStateOf(null)
    var error: String? by mutableStateOf(null)
    var busy by mutableStateOf(false)
    var theme by mutableStateOf("indigo")
    /** Heights at which this computer was seen verified: the line on the Node page. */
    var heights: List<Int> by mutableStateOf(emptyList())
    /** Mining pays the phone's mining key, so this computer never holds what it mines. Null until unlocked. */
    var canMine: Boolean? by mutableStateOf(null)
    /** What the explorer shows: rupx-cli explore's JSON lines, with the query they answer (a late refresh never mixes in). */
    var explored: Pair<String?, List<org.json.JSONObject>> by mutableStateOf(null to emptyList())
    var mining: org.rupaya.wallet.Mining? by mutableStateOf(null)
    var peers: List<Peer> by mutableStateOf(emptyList())
    /** The txid whose outputs this computer read and found paying the open request. */
    var paidTx: String? by mutableStateOf(null)
    private val notPaying = mutableSetOf<String>()
    /** A payment left savings while a request was open, and it does not pay that request. */
    var sawOtherPayment by mutableStateOf(false)
    val threads = (Runtime.getRuntime().availableProcessors() / 2).coerceAtLeast(1)
    val network get() = vault.network
    val trust get() = trustOf(info)
    private var pass: String? = null

    fun start() {
        scope.launch(io) { vault.node.startNode(peerAddr) }
        scope.launch {
            while (true) {
                val i = withContext(io) { runCatching { vault.node.info() }.getOrNull() }
                info = i
                if (i != null && (heights.lastOrNull() ?: -1) != i.height) heights = (heights + i.height).takeLast(120)
                mining = withContext(io) { runCatching { vault.node.mining() }.getOrNull() }
                pass?.let { p -> refresh(p) }
                (page as? Page.Request)?.let { r ->
                    val c = if (paidTx != null) null else approvedFor(r.copy(seen = r.seen + notPaying), history)
                    if (c != null) {
                        val rows = withContext(io) { runCatching { vault.explore(c.txid) }.getOrNull() }
                        if (rows != null) { if (paysRequest(rows, c.txid, r)) paidTx = c.txid else { notPaying += c.txid; sawOtherPayment = true } }
                    }
                }
                if (page == Page.Node) peers = withContext(io) { runCatching { vault.peers() }.getOrDefault(emptyList()) }
                if (page == Page.Explorer(null)) withContext(io) { runCatching { vault.explore(null) }.getOrNull() }?.let { if (page == Page.Explorer(null)) explored = null to it }
                delay(2000)
            }
        }
    }

    private suspend fun refresh(p: String) {
        runCatching { withContext(io) { vault.savings(p) to vault.history(p) } }
            .onSuccess { (s, h) -> savings = s; history = h }
        if (canMine == null) canMine = withContext(io) { runCatching { vault.miningKey(p) != null }.getOrNull() }
    }

    private fun act(block: suspend () -> Unit) {
        if (busy) return
        busy = true
        error = null
        scope.launch {
            try { block() } catch (e: WalletError) { error = e.code } catch (e: Exception) { error = e.message ?: "FAILED" }
            busy = false
        }
    }

    fun pair(code: String, passphrase: String) = act {
        if (passphrase.length < 8) throw WalletError("SHORT_PASSPHRASE")
        withContext(io) { vault.pair(code, passphrase) }
        pass = passphrase
        refresh(passphrase)
        page = Page.Vault
    }

    fun unlock(passphrase: String) = act {
        withContext(io) {
            if (!vault.watchOnly(passphrase)) throw WalletError("NOT_WATCH") // never run with the 24 words in this process
            vault.savings(passphrase)
        }
        pass = passphrase
        refresh(passphrase)
        page = Page.Vault
    }

    fun go(p: Page) {
        error = null
        notice = null
        page = p
        if (p == Page.Receive && receive == null) newAddress()
    }

    fun newAddress() = act { receive = withContext(io) { vault.receiveAddress(pass!!) } }

    fun request(address: String, amountText: String) {
        val paisa = org.rupaya.wallet.Amount.parseInput(amountText)
        val a = address.trim()
        error = when {
            !requestAddressOk(a, vault.network) -> if (a.substringAfter('1').length > 80) "SILENT_PAYMENT" else "BAD_ADDRESS"
            paisa == null || paisa <= 0 -> "AMOUNT_RANGE"
            paisa > (savings?.spendable ?: 0) -> "INSUFFICIENT_FUNDS"
            else -> null
        }
        if (error == null) { paidTx = null; notPaying.clear(); sawOtherPayment = false; page = Page.Request(a, paisa!!, history.map { it.txid }.toSet()) }
    }

    /** Test networks only: mainnet has no genesis block until launch day, and the node refuses it before. */
    fun mine(on: Boolean) = act {
        withContext(io) {
            if (!on) vault.node.stopMining()
            else if (!vault.node.startMining(pass ?: throw WalletError("LOCKED"), threads)) throw WalletError("MINE_FAILED")
        }
        mining = withContext(io) { runCatching { vault.node.mining() }.getOrNull() }
    }

    /** Look up a height, block hash or txid on this computer's own node; blank shows the newest blocks. */
    fun explore(query: String?) = act {
        val q = query?.trim()?.lowercase()?.takeIf { it.isNotEmpty() }
        explored = q to withContext(io) { vault.explore(q) }
        page = Page.Explorer(q)
    }

    fun qr(text: String) = vault.qr(text)

    /** Calm line over every page; set when a page failed and the window recovered. */
    var notice: String? by mutableStateOf(null)
    private var lastCrash = 0L

    /** A page threw while drawing: land somewhere safe instead of closing the app. Twice in 5 s locks it. */
    fun recover(e: Throwable) {
        System.err.println("rupaya: page ${page::class.simpleName} failed, recovered: $e")
        val now = System.currentTimeMillis()
        val again = now - lastCrash < 5_000
        lastCrash = now
        error = null
        page = when {
            again && pass != null -> { lock(); Page.Unlock }
            pass != null -> Page.Vault
            vault.paired() -> Page.Unlock
            else -> Page.Pair
        }
        notice = "That page hit a problem and was closed. Your savings are safe; nothing was sent."
    }

    /** Set by main: saves the choice and reopens the app on that network (the node runs once per process, as on the phone). */
    var switchTo: (org.rupaya.wallet.Network) -> Unit = {}
    /** Set by main: saves a peer for this network and reopens the app to use it. */
    var usePeer: (String) -> Unit = {}
    val peer get() = peerAddr

    fun lock() { pass = null; savings = null; history = emptyList(); receive = null; canMine = null; page = Page.Unlock }

    fun close() {
        runCatching { vault.node.stopMining() }
        runCatching { vault.stopNode() }
        scope.cancel()
    }
}
