package org.rupaya.wallet.desktop

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.assertNull
import org.junit.Test
import org.rupaya.wallet.SpendRequest
import org.rupaya.wallet.NodeInfo

class DesktopTest {
    /** Honest status: "verified" only when every known header has its block checked and a peer is there. */
    private class Cli(val answer: String) : org.rupaya.wallet.Bridge {
        override fun call(args: List<String>, passphrase: String?) = answer
        override fun startNode(args: List<String>) = true
        override fun qr(text: String): org.rupaya.wallet.QrMatrix? = null
        override fun mineStart(rpc: String, key: String, threads: Int) = false
        override fun mineStop() {}
        override fun mineStatus() = LongArray(0)
    }

    @Test fun aFullWalletFileIsNotTakenForAWatchOnlyOne() {
        val dir = java.nio.file.Files.createTempDirectory("vault").toFile()
        val net = org.rupaya.wallet.Network.REGTEST
        assertTrue(Vault(Cli("""{"error":"WATCH_ONLY"}"""), dir, net).watchOnly("p"))
        assertFalse(Vault(Cli("""{"address":"rrupx1qfull"}"""), dir, net).watchOnly("p")) // a file with the 24 words answers
        assertEquals("BAD_PASSPHRASE", runCatching { Vault(Cli("""{"error":"BAD_PASSPHRASE"}"""), dir, net).watchOnly("p") }
            .exceptionOrNull()?.let { (it as org.rupaya.wallet.WalletError).code })
    }

    @Test fun noPeersSaysThereIsNothingToJoin() {
        assertTrue(nothingToJoin(org.rupaya.wallet.NodeInfo(0, 0, 0))) // also the practice chain without the demo running
        assertFalse(nothingToJoin(org.rupaya.wallet.NodeInfo(0, 0, 1)))
        assertFalse(nothingToJoin(null)) // not before the node answers
    }

    @Test fun trustNeverClaimsVerifiedEarly() {
        assertEquals(Trust.STARTING, trustOf(null))
        assertEquals(Trust.CONNECTING, trustOf(NodeInfo(0, 0, 0)))
        assertEquals(Trust.CATCHING_UP, trustOf(NodeInfo(0, 0, 1))) // a peer that has sent no headers yet
        assertEquals(Trust.CATCHING_UP, trustOf(NodeInfo(185, 186, 1)))
        assertEquals(Trust.CATCHING_UP, trustOf(NodeInfo(185, 186, 0)))
        assertEquals(Trust.CONNECTING, trustOf(NodeInfo(186, 186, 0))) // alone, it cannot know of newer blocks
        assertEquals(Trust.VERIFIED, trustOf(NodeInfo(186, 186, 1)))
    }

    /** The request page says "approved" only for a new payment out, of at least the amount, that a block holds. */
    @Test fun requestIsApprovedOnlyByANewPaymentInABlock() {
        val old = org.rupaya.wallet.Payment("a", false, 300_000_000, "CONFIRMED", 3, 10)
        val r = Page.Request("rrupx1x", 250_000_000, setOf("a"))
        assertNull(approvedFor(r, listOf(old))) // there before the request
        val pending = org.rupaya.wallet.Payment("b", false, 250_159_800, "PENDING", 0, null)
        assertNull(approvedFor(r, listOf(pending, old))) // no block holds it yet
        assertNull(approvedFor(r, listOf(org.rupaya.wallet.Payment("c", true, 250_159_800, "CONFIRMED", 1, 11), old))) // money in
        assertNull(approvedFor(r, listOf(pending.copy(amount = 100, height = 11), old))) // a smaller payment
        assertEquals("b", approvedFor(r, listOf(pending.copy(state = "CONFIRMED", confirmations = 1, height = 11), old))?.txid)
    }

    /** The request the phone approves: exact paisa through text, nothing else accepted. */
    @Test fun switchingNetworkRelaunchesWithoutTheOldNetworkOrPeer() {
        assertEquals(listOf("-cp", "x", "Main", "--datadir=/d"),
            relaunchArgs(listOf("-cp", "x", "Main", "--datadir=/d", "--network=regtest", "--connect=127.0.0.1:1")))
        val me = ProcessHandle.current().info() // the relaunch needs the running command line from the OS
        assert(me.command().isPresent && me.arguments().isPresent)
    }

    @Test fun requestsOnlyTakeAddressesThePhoneCanPayFromSavings() {
        val n = org.rupaya.wallet.Network.REGTEST
        assert(requestAddressOk("rrupx1qdfde705ldf2d34x69yrdnsppsw08d72qtcwj66dcx86ymhtdex5wup6jpq", n)) // a savings address
        assert(!requestAddressOk("rrupx1qqp9z0ql3cfexdvcg3p5qhxwwrsmnk6jmujzsywnquxdy7sk5zc2w3grxwe46qgtc6wl98qpzm8mmezg37m8tq3n732txza03uqw7sypprdq9wusz8", n)) // silent payment
        assert(!requestAddressOk("trupx1qdfde705ldf2d34x69yrdnsppsw08d72qtcwj66dcx86ymhtdex5wup6jpq", n)) // another network
    }

    @Test fun aRequestIsPaidOnlyByAnOutputToItsAddressOfItsAmount() {
        val r = Page.Request("rrupx1qshop", 250_000_000, emptySet())
        fun tx(to: String, amt: String) = listOf(org.json.JSONObject("""{"txid":"t1","outputs":[{"type":"savings","amount":"17.49","to":"rrupx1qchange"},{"type":"savings","amount":"$amt","to":"$to"}]}"""))
        assert(paysRequest(tx("rrupx1qshop", "2.50000000"), "t1", r))
        assert(!paysRequest(tx("rrupx1qother", "2.50000000"), "t1", r)) // same amount, someone else
        assert(!paysRequest(tx("rrupx1qshop", "2.4"), "t1", r))
        assert(!paysRequest(tx("rrupx1qshop", "2.50000000"), "t2", r))
    }

    @Test fun aPairingCodeThatChangedOnTheWayIsRefused() {
        val code = "rupxwatch1:regtest:0:0:" + "ab".repeat(64)
        val copied = org.rupaya.wallet.PairingCode.withCheck(code)
        assertEquals("ba7816bf", org.rupaya.wallet.PairingCode.check("abc")) // 8 hex of SHA-256, as the phone and any other tool compute it
        assertEquals(code, org.rupaya.wallet.PairingCode.verified(copied))
        assertNull(org.rupaya.wallet.PairingCode.verified(copied.replaceFirst("ab", "ac")))
        assertNull(org.rupaya.wallet.PairingCode.verified(copied.dropLast(1) + "0".takeIf { !copied.endsWith("0") }.orEmpty().ifEmpty { "1" }))
        assertEquals(code, org.rupaya.wallet.PairingCode.verified(code)) // from rupx-cli, no check: taken as is
    }

    @Test fun addressLinesNeverEndInALoneCharacter() {
        for (len in 20..70) {
            val a = "x".repeat(len)
            val lines = addressLines(a).split("\n")
            assertEquals(a, lines.joinToString("") { it.replace(" ", "") })
            lines.flatMap { it.split(" ") }.forEach { g -> assert(g.length in 4..7) { "len $len: group '$g'" } }
        }
    }

    @Test fun spendRequestRoundTrips() {
        val a = "rrupx1q8tyr6a9g2uws3lgrsm5pay6pvpdq7wrcfxtdxs6y7f8h9z0mxj759y5xft"
        val t = SpendRequest.encode(a, 250_000_001L)
        assertEquals("rupx:$a?amount=2.50000001&from=savings", t)
        assertEquals(a to 250_000_001L, SpendRequest.decode(t))
        assertNull(SpendRequest.decode("rupx:$a?amount=2.5")) // not from savings
        assertNull(SpendRequest.decode("rupx:$a?amount=0&from=savings"))
        assertNull(SpendRequest.decode("rupx:$a?amount=1.123456789&from=savings")) // 9 decimals: not exact paisa
        assertNull(SpendRequest.decode("rupx:$a?amount=1&from=savings&to=evil"))
    }
}
