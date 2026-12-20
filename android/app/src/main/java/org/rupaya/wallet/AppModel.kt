package org.rupaya.wallet

import android.content.Context
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

sealed interface Screen {
    data object Welcome : Screen
    data object CreatePass : Screen
    data object RestoreWords : Screen
    data class RestorePass(val words: List<String>) : Screen
    data object Backup : Screen
    data class Quiz(val quiz: BackupQuiz) : Screen
    data object Unlock : Screen
    data object Home : Screen
    data object Receive : Screen
    data object Send : Screen
    data class PaymentDetail(val txid: String) : Screen
    /** The last look before money moves: amount, fee, total and the address. */
    data class ConfirmSend(val to: String, val amount: Long, val fee: Long, val total: Long, val fromSavings: Boolean = false) : Screen
    data object Settings : Screen
    /** The pairing code a desktop strong box needs to watch savings: public keys only. */
    data object PairComputer : Screen
}

/** What the app remembers between runs. Never the words or the passphrase. */
interface Prefs {
    var backedUp: Boolean
    var peer: String
    var theme: String
    /** "testnet" or "regtest"; read once at start, so a change applies on the next start. */
    var network: String
    /** PaymentNotes.saved for this network's wallet: what was already notified. */
    var notified: String
    /** "Let other nodes connect to this phone" (only ever on Wi-Fi while charging). */
    var letConnect: Boolean
}

/** The phone's power, read from the system's battery broadcast. */
data class PowerState(val plugged: Boolean, val level: Int, val tempC: Double)

/**
 * Why mining must wait, or null. Mining runs only on the charger, from 30 % battery (it keeps going
 * down to 25 %), and below 37 °C (it keeps going up to 40 °C): a phone left mining stays cool and charged.
 * The gaps keep it from starting and stopping every few seconds at a limit. It also needs at least
 * one peer (null: the node did not answer): alone, it would mine a chain the network later discards.
 */
fun miningPause(p: PowerState?, mining: Boolean, peers: Int?): String? = when {
    p != null && !p.plugged -> "pause_unplugged" // p null: no reading (tests), no power limit
    p != null && p.level < (if (mining) 25 else 30) -> "pause_battery"
    p != null && p.tempC >= (if (mining) 40.0 else 37.0) -> "pause_hot"
    peers == null || peers == 0 -> "pause_no_peers"
    else -> null
}

/**
 * The emulator reaches its computer at 10.0.2.2. A real phone on USB reaches it at 127.0.0.1 once the
 * computer runs `adb reverse tcp:27865 tcp:27865`; any other node is set in Settings.
 */
fun defaultPeer(net: Network): String {
    if (net != Network.REGTEST) return net.defaultPeer // testnet: the seed peers compiled into the node
    val emulator = android.os.Build.FINGERPRINT.contains("generic") || android.os.Build.HARDWARE.contains("ranchu")
    return if (emulator) Network.REGTEST.defaultPeer else "127.0.0.1:27865"
}

class AndroidPrefs(context: Context) : Prefs {
    private val p = context.getSharedPreferences("rupaya", Context.MODE_PRIVATE)
    override var network: String
        // New installs join the testnet; one that already holds a regtest wallet (from before there
        // was a choice) stays there until switched in Settings.
        get() = p.getString("network", null) ?: if (p.getBoolean("backed_up", false)) "regtest" else "testnet"
        set(v) { p.edit().putString("network", v).commit() }
    private val net = Network.named(network) // fixed for this run, like the node
    /** Each network has its own wallet, so its own backup flag and peer. Regtest keeps the keys it had before. */
    private fun key(name: String) = if (net == Network.REGTEST) name else "$name.${net.dirName}"
    override var backedUp: Boolean
        get() = p.getBoolean(key("backed_up"), false)
        set(v) { p.edit().putBoolean(key("backed_up"), v).commit() } // written before we go on: start() trusts it
    override var peer: String
        get() = p.getString(key("peer"), null) ?: defaultPeer(net)
        set(v) = p.edit().putString(key("peer"), v).apply()
    override var theme: String
        get() = p.getString("theme", "indigo") ?: "indigo"
        set(v) = p.edit().putString("theme", v).apply()
    override var notified: String
        get() = p.getString("notified.${net.dirName}", "") ?: ""
        set(v) { p.edit().putString("notified.${net.dirName}", v).commit() } // on disk before anything is posted
    override var letConnect: Boolean
        get() = p.getBoolean("let_connect", true)
        set(v) = p.edit().putBoolean("let_connect", v).apply()
}

/**
 * The screens' state and the rules between them. The invariant the design asks for: the receive
 * address is reachable only after the backup quiz passed (or the wallet came from 24 words).
 */
class AppModel(
    val wallet: Wallet, val prefs: Prefs, private val io: CoroutineDispatcher = Dispatchers.IO,
    val mnemonic: Mnemonic? = null, // null in tests that use made-up words; the core checks again on restore
    private val power: () -> PowerState? = { null },
    /** Lives as long as the process: the mining guard keeps checking with the app in the background. */
    val background: CoroutineScope? = null,
    /** Posts system notifications (NodeService); tests collect them. */
    private val onNotes: (List<Post>) -> Unit = {},
    /** Should the node listen now (shouldListen), and the Wi-Fi gateway for the router mapping. */
    private val conditions: () -> Pair<Boolean, String?> = { false to null },
    private val clock: () -> Long = { System.currentTimeMillis() },
) {
    var screen by mutableStateOf<Screen>(Screen.Welcome)
        private set
    var busy by mutableStateOf(false)
        private set
    var error by mutableStateOf<String?>(null)
    var notice by mutableStateOf<String?>(null)
    var theme by mutableStateOf(prefs.theme)
        private set

    var info by mutableStateOf<NodeInfo?>(null)
        private set
    var nodeUp by mutableStateOf(false)
        private set
    /** null: the node did not say (older node, or not running). */
    var reach by mutableStateOf<Reach?>(null)
        private set
    /** The node was started listening (and mapping), see shouldListen. */
    var listening = false
        private set
    /** The Wi-Fi gateway the node was started with (null when not listening). */
    private var listenGateway: String? = null
    /** The user pressed Stop: nothing restarts the node until the app is opened again. */
    var userStopped = false
        private set
    private var starting = false
    private var nextStartMs = 0L
    private var startBackoffMs = START_RETRY_MS
    private val listenSwitch = ListenSwitch()
    private var notes: PaymentNotes? = null
    private val grouper = Grouper()

    /** The app is in front: the block-found count starts again. */
    fun opened() = grouper.opened()
    var balance by mutableStateOf<Balance?>(null)
        private set
    var history by mutableStateOf<List<Payment>>(emptyList())
        private set
    var address by mutableStateOf<String?>(null)
        private set
    /** Incoming coins still under 6 blocks: part of the balance, said apart so it never overclaims. */
    val arriving: Long get() = history.filter { it.incoming && it.state != "FAILED" && it.confirmations < 6 }.sumOf { it.amount }
    /** The newest incoming payment seen since the home screen opened: the moment worth celebrating. */
    var justReceived by mutableStateOf<Payment?>(null)

    /** Test mining: the miner's state, its hash rate over the last poll, and how many threads to use. */
    var mining by mutableStateOf<Mining?>(null)
        private set
    var hashRate by mutableStateOf(0.0)
        private set
    var mineThreads by mutableStateOf(2)
        private set
    private var lastSample: Pair<Long, Long>? = null // (time ms, hashes)
    /** The user asked to mine; the guard runs the miner only while miningPause allows. */
    var mineWanted by mutableStateOf(false)
        private set
    var minePause by mutableStateOf<String?>(null)
        private set
    private var guard: Job? = null

    /** Words exist only between create and a passed quiz. */
    var words: List<String>? = null
        private set
    private var pass: String? = null
    private var started = false

    fun start() {
        if (started) return
        started = true
        startNode()
        screen = when {
            wallet.exists() && !prefs.backedUp -> {
                wallet.discardUnbacked() // its address was never shown, so it holds nothing
                notice = "unfinished_backup"
                Screen.Welcome
            }
            wallet.exists() -> Screen.Unlock
            else -> Screen.Welcome
        }
    }

    private fun startNode() {
        val (want, gateway) = conditions()
        listening = want
        listenGateway = gateway.takeIf { want }
        nodeUp = wallet.startNode(prefs.peer, listen = want, gateway = gateway)
    }

    /** Start (or restart) the node off the main thread; Compose state is written back on the caller's (Main). */
    private suspend fun startNodeAsync(restart: Boolean): Boolean {
        if (starting) return nodeUp
        starting = true
        try {
            val (want, gateway) = conditions()
            val wasMining = restart && mining?.on == true
            val ok = withContext(io) {
                if (wasMining) wallet.stopMining() // the guard starts it again on the new node
                if (restart) wallet.stopNode()
                wallet.startNode(prefs.peer, listen = want, gateway = gateway)
            }
            listening = want
            listenGateway = gateway.takeIf { want }
            nodeUp = ok
            return ok
        } finally {
            starting = false
        }
    }

    /** The app was opened again after Stop: the node comes back. */
    suspend fun resumeNode() {
        userStopped = false
        if (started && !nodeUp) startNodeAsync(restart = false)
    }

    /** The notification's Stop: miner, then node. The app starts them again when it is opened. */
    suspend fun stopAll() {
        if (mineWanted || mining?.on == true) stopMining()
        userStopped = true
        withContext(io) { wallet.stopNode() }
        nodeUp = false
        info = null
        reach = null
    }

    /**
     * NodeService calls this every few seconds while the app is in the background: node state,
     * the wallet (and so notifications) when unlocked, and switching listening on or off when the
     * phone's Wi-Fi and charging have changed for good (ListenSwitch).
     */
    suspend fun serviceTick(nowMs: Long = clock()) {
        if (!nodeUp) {
            // A start that failed (port still busy after a restart, say) is tried again, waiting
            // longer each time, unless the user pressed Stop.
            if (userStopped || !started || nowMs < nextStartMs) return
            if (startNodeAsync(restart = false)) startBackoffMs = START_RETRY_MS
            else {
                nextStartMs = nowMs + startBackoffMs
                startBackoffMs = minOf(startBackoffMs * 2, START_RETRY_MAX_MS)
            }
            return
        }
        if (pass != null) refresh()
        else {
            info = runCatching { withContext(io) { wallet.info() } }.getOrNull()
            reach = runCatching { withContext(io) { wallet.reach() } }.getOrNull()
        }
        val (want, gateway) = conditions()
        // Restart when listening should switch on or off, or the phone moved to another Wi-Fi
        // (another router to ask), once the change has held for two minutes.
        if (listenSwitch.due(want, listening, nowMs, gateway, listenGateway)) {
            if (!startNodeAsync(restart = true)) nextStartMs = nowMs + startBackoffMs
        }
    }

    fun go(s: Screen) {
        val gated = s == Screen.Receive || s == Screen.Home || s == Screen.Send || s is Screen.ConfirmSend || s is Screen.PaymentDetail ||
            s == Screen.PairComputer
        if (gated && (!prefs.backedUp || pass == null)) return // never show an address before the backup
        error = null
        screen = s
    }

    fun back() {
        when (screen) {
            Screen.Receive, Screen.Settings, Screen.Send, is Screen.PaymentDetail -> go(Screen.Home)
            is Screen.ConfirmSend -> go(Screen.Send)
            Screen.PairComputer -> go(Screen.Settings)
            Screen.CreatePass -> go(Screen.Welcome)
            Screen.RestoreWords -> go(if (wallet.exists()) Screen.Unlock else Screen.Welcome)
            is Screen.RestorePass -> go(Screen.RestoreWords)
            is Screen.Quiz -> go(Screen.Backup)
            else -> {}
        }
    }

    private suspend fun <T> work(block: () -> T): T? {
        busy = true
        error = null
        return try {
            withContext(io) { block() }
        } catch (e: WalletError) {
            error = e.code
            null
        } catch (e: org.json.JSONException) { // output we cannot read is an error on screen, not a crash
            error = "BAD_OUTPUT"
            null
        } finally {
            busy = false
        }
    }

    suspend fun create(p1: String, p2: String) {
        if (busy) return // a second tap while the keys are made must not leave a stale error behind
        if (!passOk(p1, p2)) return
        val w = work { wallet.create(p1) } ?: return
        prefs.notified = "" // a new wallet: its first load notifies nothing
        notes = null
        pass = p1
        words = w
        prefs.backedUp = false
        screen = Screen.Backup
    }

    fun wroteThemDown() {
        val w = words ?: return
        error = null
        screen = Screen.Quiz(BackupQuiz.create(w))
    }

    fun checkQuiz(quiz: BackupQuiz, answers: List<String>) {
        if (!quiz.check(answers)) {
            error = "quiz_wrong"
            return
        }
        prefs.backedUp = true
        words = null
        error = null
        screen = Screen.Home
    }

    fun restoreWords(text: String) {
        val w = text.trim().split(Regex("\\s+")).filter { it.isNotEmpty() }
        if (w.size != 24) {
            error = "need_24"
            return
        }
        if (mnemonic != null && !mnemonic.valid(w)) {
            error = if (mnemonic.unknown(w).isEmpty()) "BAD_MNEMONIC" else "word_unknown"
            return
        }
        error = null
        screen = Screen.RestorePass(w)
    }

    suspend fun restore(w: List<String>, p1: String, p2: String) {
        if (busy) return
        if (!passOk(p1, p2)) return
        work { wallet.restore(w, p1) } ?: return
        prefs.notified = "" // what the words bring back is old news
        notes = null
        pass = p1
        address = null // a forgotten-passphrase restore replaces the wallet that was open
        prefs.backedUp = true // the words came from the user's own paper
        screen = Screen.Home
    }

    suspend fun unlock(p: String) {
        val a = work { wallet.address(p) } ?: return
        pass = p
        address = a
        screen = Screen.Home
    }

    private fun passOk(p1: String, p2: String): Boolean {
        error = when {
            p1.length < 8 -> "pass_short"
            p1 != p2 -> "pass_differ"
            else -> null
        }
        return error == null
    }

    /** One refresh of node and wallet state; the home screen calls it every few seconds. */
    suspend fun refresh() {
        val p = pass ?: return
        if (refreshing) return // the home screen and the service both poll; one at a time
        refreshing = true
        try { refreshNow(p) } finally { refreshing = false }
    }

    private var refreshing = false

    private suspend fun refreshNow(p: String) {
        reach = runCatching { withContext(io) { wallet.reach() } }.getOrNull()
        // Each wallet call decrypts the file (PBKDF2), so only read it again when a block arrived,
        // or 20 s after the last read to catch payments still waiting for a block. Time, not a
        // poll count: the screen polls every 4 s, the service every 15 s.
        val now = runCatching { withContext(io) { wallet.info() } }.getOrNull()
        val t = clock()
        if (balance != null && now != null && now.height == walletHeight && t - lastReadMs < READ_EVERY_MS) {
            info = now
            return
        }
        lastReadMs = t
        try {
            val (i, b, h, a) = withContext(io) {
                // History first: blocks can land between the two reads (mining), and a balance read
                // later counts every coin that history shows as arriving, so arriving <= total.
                val h = wallet.history(p)
                val b = wallet.balance(p)
                val a = address ?: wallet.address(p)
                Quad(runCatching { wallet.info() }.getOrNull(), b, h, a) // after the sync, so both agree
            }
            info = i
            address = a
            val before = history.map { it.txid }.toSet()
            val fresh = h.firstOrNull { it.incoming && it.txid !in before }
            if (fresh != null && balance != null) justReceived = fresh // not on the first load
            balance = b
            history = h
            val n = notes ?: PaymentNotes(prefs.notified).also { notes = it }
            val due = n.update(h)
            prefs.notified = n.saved // stored before posting: a crash loses a note, never doubles one
            if (due.isNotEmpty()) onNotes(grouper.group(due))
            walletHeight = b.height
        } catch (e: Exception) { // WalletError or unreadable output: keep the last good screen
            if (e !is WalletError && e !is org.json.JSONException) throw e
            info = runCatching { withContext(io) { wallet.info() } }.getOrNull()
        }
    }

    suspend fun startMining() {
        if (pass == null) return
        mineWanted = true
        guardTick()
        background?.let { scope ->
            guard?.cancel()
            guard = scope.launch {
                while (mineWanted) {
                    delay(5000)
                    guardTick()
                }
            }
        }
    }

    suspend fun stopMining() {
        mineWanted = false
        guard?.cancel()
        guard = null
        minePause = null
        withContext(io) { wallet.stopMining() }
        pollMining()
    }

    /** Run or pause the miner to match what the user asked and what the phone's power allows. */
    suspend fun guardTick() {
        val p = pass ?: return
        val on = withContext(io) { wallet.mining().on }
        val peers = runCatching { withContext(io) { wallet.info() } }.getOrNull()?.peers
        val why = if (mineWanted) miningPause(power(), on, peers) else null
        minePause = why
        try {
            if (mineWanted && why == null && !on) {
                withContext(io) { if (!wallet.startMining(p, mineThreads)) throw WalletError("mine_busy") }
                lastSample = null
            } else if (on && (!mineWanted || why != null)) {
                withContext(io) { wallet.stopMining() }
            }
        } catch (e: WalletError) {
            error = e.code
        }
        pollMining()
    }

    /** The send form, kept while the user goes to the confirm screen and back. */
    var sendTo by mutableStateOf("")
    var sendAmount by mutableStateOf("")
    /** Set by a desktop spend request: the payment comes out of savings, which only this phone can sign. */
    var sendFromSavings by mutableStateOf(false)
    var savings by mutableStateOf<Long?>(null)
        private set
    var pairing by mutableStateOf<String?>(null)
        private set

    /** Typed or pasted into "To": a desktop spend request (rupx:…&from=savings) fills the whole form. */
    fun enterSendTo(text: String) {
        val r = SpendRequest.decode(text)
        if (r == null) { sendTo = text; sendFromSavings = false; return } // an edited request is a plain payment again
        sendTo = r.first
        sendAmount = Amount.cli(r.second).trimEnd('0').trimEnd('.')
        sendFromSavings = true
    }

    /** The request asks for more than savings hold: said under the amount, before Review (the fee comes on top). */
    val savingsShort get() = sendFromSavings && savings != null && (Amount.parseInput(sendAmount) ?: 0) > savings!!

    suspend fun loadSavings() {
        val p = pass ?: return
        savings = work { wallet.savings(p) }
    }

    suspend fun loadPairing() {
        val p = pass ?: return
        if (pairing == null) pairing = work { wallet.pairingCode(p) }
    }

    suspend fun reviewSend() {
        val p = pass ?: return
        val paisa = Amount.parseInput(sendAmount)
        if (paisa == null || paisa <= 0) {
            error = "AMOUNT_RANGE"
            return
        }
        val to = sendTo.trim()
        val pv = work { wallet.previewSend(to, paisa, p, sendFromSavings) }
        if (pv == null) {
            if (sendFromSavings && error in setOf("INSUFFICIENT_FUNDS", "BAD_ADDRESS")) error = "SAVINGS_$error"
            return
        }
        go(Screen.ConfirmSend(to, pv.amount, pv.fee, pv.total, sendFromSavings))
    }

    suspend fun confirmSend(c: Screen.ConfirmSend) {
        val p = pass ?: return
        work { wallet.send(c.to, c.amount, p, c.fromSavings) } ?: return
        sendTo = ""
        sendAmount = ""
        sendFromSavings = false
        savings = null
        notice = "sent"
        walletHeight = -1 // read balance and history again at the next refresh
        go(Screen.Home)
    }

    fun setNetwork(name: String) {
        prefs.network = name
        notice = "network_restart"
    }

    fun changeMineThreads(by: Int, cores: Int) {
        mineThreads = (mineThreads + by).coerceIn(1, maxOf(1, cores))
    }

    /** Called every couple of seconds while the home screen shows; the rate is hashes over that time. */
    fun pollMining(nowMs: Long = System.currentTimeMillis()) {
        val s = wallet.mining()
        val last = lastSample
        hashRate = when {
            !s.on -> 0.0
            last != null && nowMs > last.first && s.hashes >= last.second -> (s.hashes - last.second) * 1000.0 / (nowMs - last.first)
            else -> hashRate
        }
        lastSample = if (s.on) nowMs to s.hashes else null
        mining = s
    }

    fun setPeer(peer: String) {
        prefs.peer = peer.trim()
        notice = "peer_restart"
    }

    var letConnect by mutableStateOf(prefs.letConnect)
        private set

    /** Takes effect within a few minutes: the service restarts the node when it should listen (ListenSwitch). */
    fun chooseLetConnect(v: Boolean) {
        prefs.letConnect = v
        letConnect = v
    }

    fun chooseTheme(t: String) {
        prefs.theme = t
        theme = t
    }

    fun qr(text: String) = wallet.qr(text)

    private var walletHeight = -1
    private var lastReadMs = 0L

    companion object {
        const val READ_EVERY_MS = 20_000L
        const val START_RETRY_MS = 15_000L
        const val START_RETRY_MAX_MS = 300_000L
    }

    private data class Quad<A, B, C, D>(val a: A, val b: B, val c: C, val d: D)
}
