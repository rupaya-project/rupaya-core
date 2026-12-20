package org.rupaya.wallet

import org.json.JSONObject
import java.io.File

class WalletError(val code: String) : Exception(code)

data class NodeInfo(val height: Int, val headers: Int, val peers: Int)
data class Balance(val total: Long, val spendable: Long, val height: Int)
data class SendPreview(val amount: Long, val fee: Long, val total: Long)
data class Mining(val on: Boolean, val hashes: Long, val threads: Int, val blocks: Long, val problem: Int)
/** height: the block it is in (confirmed only); fee: what we paid (sent only). */
data class Payment(val txid: String, val incoming: Boolean, val amount: Long, val state: String, val confirmations: Int,
                   val height: Int? = null, val fee: Long? = null, val mined: Boolean = false)
/** From the node's getreachability: the router mapping, and whether a peer from outside came in. */
data class Reach(val mapping: String, val external: String, val reachable: Boolean)

/** Where the node and its peers live. The app runs a node of its own; there is no server. */
data class Network(val flag: String, val dirName: String, val defaultPeer: String, val ready: Boolean = true) {
    companion object {
        /** Not ready until its genesis block is mined on launch day (T134): the node refuses it before. */
        val MAINNET = Network("-mainnet", "mainnet", "", ready = false)
        // The emulator reaches the computer it runs on at 10.0.2.2; regtest's port is 27865.
        val REGTEST = Network("-regtest", "regtest", "10.0.2.2:27865")
        val TESTNET = Network("-testnet", "testnet", "")
        val ALL = listOf(MAINNET, TESTNET, REGTEST)
        /** An unknown name, or a network that is not ready yet, falls back to the testnet. */
        fun named(name: String) = ALL.firstOrNull { it.dirName == name && it.ready } ?: TESTNET
    }
}

/**
 * The wallet commands the screens use, each one rupx-cli command through the bridge, with the
 * same JSON. Calls block: run them off the main thread.
 */
class Wallet(private val bridge: Bridge, filesDir: File, val network: Network = Network.REGTEST) {
    val dir = File(filesDir, network.dirName)
    val file = File(dir, "wallet.dat")
    private val base get() = listOfNotNull(network.flag.takeIf { network != Network.MAINNET }, "-datadir=${dir.path}")

    fun exists() = file.exists()

    /**
     * Light mode keeps headers only, but a light node has no blocks for the wallet to scan, so it
     * cannot find incoming payments yet (needs a protocol addition). Until then the app's node is
     * a full node; on regtest and testnet that is small.
     */
    fun startNode(peer: String, light: Boolean = false, listen: Boolean = false, gateway: String? = null): Boolean {
        dir.mkdirs()
        return bridge.startNode(base + nodeArgs(peer, light, listen, gateway))
    }

    /** Ask the node to stop and wait (up to 10 s) until its thread has ended. */
    fun stopNode() {
        runCatching { bridge.call(base + "stop") }
        repeat(100) { if (!bridge.nodeRunning()) return; Thread.sleep(100) }
    }

    fun reach(): Reach {
        val r = one(listOf("getreachability")).getJSONObject("result")
        return Reach(r.getString("mapping"), r.getString("external"), r.getBoolean("reachable"))
    }

    private fun lines(args: List<String>, pass: String? = null): List<JSONObject> {
        val out = bridge.call(base + args, pass)
        val objs = out.lineSequence().filter { it.isNotBlank() }.map { JSONObject(it) }.toList()
        objs.firstOrNull { it.has("error") }?.let { throw WalletError(it.getString("error")) }
        return objs
    }

    private fun one(args: List<String>, pass: String? = null): JSONObject =
        lines(args, pass).firstOrNull() ?: throw WalletError("EMPTY")

    fun info(): NodeInfo {
        val r = one(listOf("getinfo")).getJSONObject("result")
        return NodeInfo(r.getInt("height"), r.getInt("headers"), r.getInt("peers"))
    }

    /** A new wallet; returns its 24 words, shown once. */
    fun create(pass: String): List<String> = one(listOf("wallet", "create"), pass).getString("words").split(" ")

    /**
     * Restore from the 24 words. rupx-cli never overwrites a wallet, so a forgotten passphrase sets
     * the old file aside first (kept: it still opens with the old passphrase) and puts it back if
     * the restore fails.
     */
    fun restore(words: List<String>, pass: String) {
        val old = if (file.exists()) File(dir, "wallet.dat.old-${System.currentTimeMillis()}") else null
        if (old != null && !file.renameTo(old)) throw WalletError("IO")
        try {
            one(listOf("wallet", "restore", words.joinToString(" ") { it.trim().lowercase() }), pass)
        } catch (e: Exception) {
            if (old != null && !file.exists()) old.renameTo(file)
            throw e
        }
    }

    fun address(pass: String): String = one(listOf("wallet", "address"), pass).getString("address")

    fun balance(pass: String): Balance {
        val o = one(listOf("wallet", "balance"), pass)
        return Balance(Amount.parse(o.getString("balance")) ?: 0, Amount.parse(o.getString("spendable")) ?: 0, o.getInt("height"))
    }

    fun history(pass: String): List<Payment> = lines(listOf("wallet", "history"), pass).map {
        Payment(
            it.getString("txid"), it.getString("direction") == "in", Amount.parse(it.getString("amount")) ?: 0,
            it.getString("state"), it.getInt("confirmations"),
            if (it.has("height")) it.getInt("height") else null, if (it.has("fee")) Amount.parse(it.getString("fee")) else null,
            it.optBoolean("mined"),
        )
    }.asReversed()

    /** Mining pays the wallet's mining key; its blocks show up as incoming payments. */
    fun startMining(pass: String, threads: Int): Boolean {
        val key = one(listOf("wallet", "mineaddress"), pass).getString("mining_key")
        return bridge.mineStart(File(dir, "rpc.sock").path, key, threads)
    }

    fun stopMining() = bridge.mineStop()

    fun mining(): Mining = bridge.mineStatus().let { Mining(it[0] != 0L, it[1], it[2].toInt(), it[3], it[4].toInt()) }

    /** The savings pocket (post-quantum keys): what the desktop strong box watches. */
    fun savings(pass: String): Long = Amount.parse(one(listOf("wallet", "savings"), pass).getString("savings")) ?: 0

    /** The pairing code for a desktop strong box: public savings keys and the mining key, never a secret. */
    fun pairingCode(pass: String): String = one(listOf("wallet", "savingskeys"), pass).getString("pairing")

    private fun from(savings: Boolean) = if (savings) listOf("--from", "savings") else emptyList()

    /** Amount, fee and total of a payment, without sending it or setting coins aside. */
    fun previewSend(to: String, paisa: Long, pass: String, fromSavings: Boolean = false): SendPreview {
        val o = one(listOf("send", to, Amount.cli(paisa)) + from(fromSavings) + "--preview", pass)
        return SendPreview(Amount.parse(o.getString("amount"))!!, Amount.parse(o.getString("fee"))!!, Amount.parse(o.getString("total"))!!)
    }

    /** Sign and broadcast; returns the txid. The node must accept it, or nothing is recorded. */
    fun send(to: String, paisa: Long, pass: String, fromSavings: Boolean = false): String =
        one(listOf("send", to, Amount.cli(paisa)) + from(fromSavings), pass).getString("txid")

    /** Bech32m allows upper case, which QR codes store in their compact alphanumeric mode. */
    fun qr(text: String): QrMatrix? = bridge.qr(text.uppercase())

    /**
     * A wallet whose backup quiz never passed never showed its address, so it should hold no coins.
     * Used when the app was closed between create and quiz. Set aside, never deleted, in case the
     * backed-up flag was lost.
     */
    fun discardUnbacked() {
        file.renameTo(File(dir, "wallet.dat.unbacked-${System.currentTimeMillis()}"))
    }
}

/**
 * rupxd's arguments for the phone. Testnet with no peer set: no -connect, the compiled-in seeds are
 * dialed. Listening (and the router mapping, with the gateway the phone found, since Android hides
 * the route table from apps) only when shouldListen said so; otherwise nothing is opened.
 */
fun nodeArgs(peer: String, light: Boolean, listen: Boolean, gateway: String?): List<String> =
    // 1200 s mappings: a phone is killed without warning, and its port should not stay open for hours.
    (if (listen) (gateway?.let { listOf("-natgw=$it", "-natlifetime=1200") } ?: listOf("-natpmp=0")) else listOf("-nolisten", "-natpmp=0")) +
        (if (peer.isNotBlank()) listOf("-connect=$peer") else emptyList()) +
        (if (light) listOf("-light") else emptyList())
