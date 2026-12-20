package org.rupaya.wallet

/** What the phone tells the user about, each with its own notification channel. */
enum class Note { RECEIVED_SEEN, RECEIVED_CONFIRMED, SENT_CONFIRMED, BLOCK_FOUND }

/**
 * Which payments to notify about, at most once per stage. Per txid it remembers the stage already
 * told: 1 = seen, 2 = done (6 confirmations for coins received; for coins sent, 1 confirmation:
 * the payment is in a block, which is what "sent" means to the user; for a block found, at once).
 * A stage never goes back (a reorg can lower confirmations; nothing is said again).
 *
 * `saved` is the persisted form ("txid:stage,…", or "" before the first load); the caller stores
 * the new form before posting anything, so a crash loses a notification rather than doubling one.
 * The first load only records what the wallet already holds: old history never notifies.
 */
class PaymentNotes(saved: String) {
    private val stage = mutableMapOf<String, Int>()
    private var loaded = saved.isNotEmpty()

    init {
        saved.split(',').forEach { e ->
            val i = e.lastIndexOf(':')
            if (i > 0) e.substring(i + 1).toIntOrNull()?.let { stage[e.substring(0, i)] = it }
        }
    }

    /** The notes to post for this history, newest state in; the new saved form is in [saved]. */
    fun update(history: List<Payment>): List<Pair<Note, Payment>> {
        val out = mutableListOf<Pair<Note, Payment>>()
        // A payment to yourself shows twice, out and in, under one txid: it is a send, never "received".
        val ours = history.filter { !it.incoming }.map { it.txid }.toSet()
        for (p in history) {
            if (p.state == "FAILED" || (p.incoming && !p.mined && p.txid in ours)) continue
            val known = stage[p.txid]
            if (known == null && p.confirmations > OLD) continue // found by a rescan or restore: old news
            val target = when {
                p.mined -> 2
                p.incoming -> if (p.confirmations >= 6) 2 else 1
                else -> if (p.confirmations >= 1) 2 else 1
            }
            if (target <= (known ?: 0)) continue
            stage[p.txid] = target
            if (!loaded) continue
            when {
                p.mined -> out += Note.BLOCK_FOUND to p
                p.incoming -> out += (if (target == 2) Note.RECEIVED_CONFIRMED else Note.RECEIVED_SEEN) to p
                target == 2 -> out += Note.SENT_CONFIRMED to p // sent: only the confirmation is news
            }
        }
        // Done and deep in the chain: can never notify again, so it need not be remembered.
        val deep = history.filter { it.confirmations > OLD && stage[it.txid] == 2 }.map { it.txid }
        deep.forEach { stage.remove(it) }
        loaded = true
        return out
    }

    /** Never "" once a history was seen: "" means "first load still to come". */
    val saved: String get() = if (!loaded) "" else stage.entries.joinToString(",", prefix = "v1,") { "${it.key}:${it.value}" }

    companion object { const val OLD = 100 }
}

/**
 * Whether the phone's node should listen and ask the router for a port: only on Wi-Fi that is not
 * metered, while charging, with the user's setting on, and never on the practice chain. On mobile
 * data a phone cannot be reached anyway (carrier NAT), and listening there costs battery and data.
 */
fun shouldListen(net: Network, wifi: Boolean, unmetered: Boolean, charging: Boolean, allowed: Boolean): Boolean =
    net != Network.REGTEST && wifi && unmetered && charging && allowed

/**
 * Restarting the node to switch listening costs a few seconds of sync, so it waits until the wish
 * has held for [stableMs] (2 minutes): plugging in for a moment or a Wi-Fi blip changes nothing.
 * There is no RPC to start listening at runtime; a rare restart is simpler and was chosen instead.
 */
class ListenSwitch(private val stableMs: Long = 120_000) {
    private var since: Long? = null

    /**
     * true when the node should restart now with listening = [want]: listening changes, or it
     * listens behind another gateway (another Wi-Fi, another router to ask) than [gateway].
     */
    fun due(want: Boolean, listening: Boolean, nowMs: Long, gateway: String? = null, startedWith: String? = null): Boolean {
        if (want == listening && (!want || gateway == startedWith)) { since = null; return false }
        val s = since ?: nowMs.also { since = it }
        if (nowMs - s < stableMs) return false
        since = null
        return true
    }
}

/** What is actually posted: one note, one block notification updated in place, or a summary. */
sealed interface Post {
    data class One(val note: Note, val payment: Payment) : Post
    /** The single "block found" notification: the newest block, and how many since the app was last opened. */
    data class Blocks(val latest: Payment, val sinceOpened: Int) : Post
    /** More than [Grouper.MAX_EACH] of one kind in one refresh: "4 payments arrived". */
    data class Summary(val note: Note, val count: Int) : Post
}

/** Keeps a mining phone from posting a notification per block, or a burst per payment. */
class Grouper {
    private var blocks = 0

    /** The app came to the foreground: the user has seen the blocks so far. */
    fun opened() { blocks = 0 }

    fun group(notes: List<Pair<Note, Payment>>): List<Post> {
        val out = mutableListOf<Post>()
        val found = notes.filter { it.first == Note.BLOCK_FOUND }.map { it.second }
        if (found.isNotEmpty()) {
            blocks += found.size
            out += Post.Blocks(found.maxBy { it.height ?: 0 }, blocks)
        }
        notes.filter { it.first != Note.BLOCK_FOUND }.groupBy { it.first }.forEach { (note, l) ->
            if (l.size > MAX_EACH) out += Post.Summary(note, l.size) else l.forEach { out += Post.One(note, it.second) }
        }
        return out
    }

    companion object { const val MAX_EACH = 3 }
}

/** The mining part of the ongoing notification, and whether the wake lock is held: only while the miner runs. */
enum class MineLine(val wakeLock: Boolean) { NONE(false), MINING(true), PAUSED(false) }

fun mineLine(mining: Mining?, wanted: Boolean): MineLine = when {
    mining?.on == true -> MineLine.MINING
    wanted -> MineLine.PAUSED
    else -> MineLine.NONE
}
