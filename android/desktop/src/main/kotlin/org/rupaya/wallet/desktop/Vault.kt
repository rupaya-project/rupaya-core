package org.rupaya.wallet.desktop

import org.json.JSONObject
import org.rupaya.wallet.Amount
import org.rupaya.wallet.Bridge
import org.rupaya.wallet.Network
import org.rupaya.wallet.Payment
import org.rupaya.wallet.QrMatrix
import org.rupaya.wallet.Wallet
import org.rupaya.wallet.WalletError
import java.io.File

data class Savings(val total: Long, val spendable: Long, val pending: Long, val height: Int)

/**
 * The desktop's wallet: watch-only savings (no seed, no secret key) next to a full node. The same
 * rupx-cli commands and JSON as the phone, through the same bridge. Calls block: run them off the UI thread.
 */
class Vault(private val bridge: Bridge, home: File, val network: Network) {
    /** The phone's wallet model drives the node (start, getinfo) exactly as on the phone. */
    val node = Wallet(bridge, home, network)
    val dir get() = node.dir
    private val base get() = listOfNotNull(network.flag.takeIf { network != Network.MAINNET }, "-datadir=${dir.path}")

    fun paired() = node.exists()

    private fun lines(args: List<String>, pass: String?): List<JSONObject> {
        val objs = bridge.call(base + args, pass).lineSequence().filter { it.isNotBlank() }.map { JSONObject(it) }.toList()
        objs.firstOrNull { it.has("error") }?.let { throw WalletError(it.getString("error")) }
        return objs
    }

    private fun one(args: List<String>, pass: String?) = lines(args, pass).firstOrNull() ?: throw WalletError("EMPTY")

    /** Make the watch-only wallet from the phone's pairing code. Returns how many savings keys it holds. */
    fun pair(code: String, pass: String): Int =
        one(listOf("wallet", "watch", org.rupaya.wallet.PairingCode.verified(code) ?: throw WalletError("BAD_CHECK")), pass).getInt("keys")

    /**
     * True only for a watch-only file. `wallet address` is read-only: it answers on a wallet that holds the 24 words
     * and refuses (WATCH_ONLY) on a watch file, so a full wallet pointed at by --datadir is caught before it opens.
     */
    fun watchOnly(pass: String): Boolean = try { one(listOf("wallet", "address"), pass); false } catch (e: WalletError) {
        if (e.code == "WATCH_ONLY") true else throw e
    }

    fun savings(pass: String): Savings = one(listOf("wallet", "savings"), pass).let {
        Savings(Amount.parse(it.getString("savings")) ?: 0, Amount.parse(it.getString("spendable")) ?: 0,
            Amount.parse(it.getString("pending_out")) ?: 0, it.getInt("height"))
    }

    /** The node's peers, as getpeerinfo lists them: address, the height it claims, whether the handshake finished. */
    fun peers(): List<Peer> = one(listOf("getpeerinfo"), null).getJSONArray("result").let { a ->
        (0 until a.length()).map { a.getJSONObject(it) }.filter { it.optInt("banned") == 0 }
            .map { Peer(it.getString("addr"), it.getInt("height"), it.getInt("ready") != 0) }
    }

    /** A savings address for someone to pay into (from the keys the phone shared). */
    fun receiveAddress(pass: String): String = one(listOf("wallet", "savingsaddress"), pass).getString("address")

    fun history(pass: String): List<Payment> = lines(listOf("wallet", "history"), pass).map {
        Payment(
            it.getString("txid"), it.getString("direction") == "in", Amount.parse(it.getString("amount")) ?: 0,
            it.getString("state"), it.getInt("confirmations"), if (it.has("height")) it.getInt("height") else null, null,
        )
    }.asReversed()

    /** The phone's mining public key from the pairing code, or null when the code carried none (an older rupx-cli). */
    fun miningKey(pass: String): String? = try {
        one(listOf("wallet", "mineaddress"), pass).getString("mining_key")
    } catch (e: WalletError) {
        if (e.code == "WATCH_ONLY") null else throw e
    }

    /** `rupx-cli explore`: the newest blocks (query null), or a block by height, hash or one of its txids. */
    fun explore(query: String?): List<JSONObject> = lines(listOf("explore") + listOfNotNull(query), null)

    fun qr(text: String): QrMatrix? = bridge.qr(text)

    fun stopNode() { bridge.call(base + "stop") }
}


data class Peer(val addr: String, val height: Int, val ready: Boolean)
