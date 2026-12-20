package org.rupaya.wallet

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.nio.file.Files

/** Screen logic against a fake bridge that answers like rupx-cli. */
class AppModelTest {
    private val words = (1..24).map { "w$it" }

    inner class FakeBridge(private val dir: File) : Bridge {
        var pass: String? = null
        val payments = mutableListOf<String>()
        val sent = mutableListOf<Pair<String, String>>()
        val calls = mutableListOf<List<String>>()
        var peers = 1
        var confs = 1 // every payment's confirmations, as the next history read reports them
        var blockDuringEachRead = false // mining on regtest: blocks land between two wallet reads
        override fun call(args: List<String>, passphrase: String?): String {
            calls += args
            val cmd = args.drop(2)
            val out = answer(cmd, passphrase)
            if (blockDuringEachRead && cmd.take(2) in listOf(listOf("wallet", "balance"), listOf("wallet", "history")))
                payments += "p${payments.size}"
            return out
        }
        private fun answer(cmd: List<String>, passphrase: String?): String {
            val file = File(dir, "regtest/wallet.dat")
            return when {
                cmd == listOf("getinfo") -> """{"result":{"height":${5 + payments.size},"headers":${5 + payments.size},"peers":$peers}}""" // each payment came in its own block
                cmd.take(2) == listOf("wallet", "create") -> {
                    file.parentFile.mkdirs(); file.writeText("x"); pass = passphrase
                    """{"words":"${words.joinToString(" ")}","birth_height":1}"""
                }
                cmd.take(2) == listOf("wallet", "restore") -> {
                    if (file.exists()) """{"error":"ALREADY_KNOWN"}""" // rupx-cli never overwrites a wallet
                    else if (cmd[2].split(" ").size != 24) """{"error":"BAD_MNEMONIC"}"""
                    else { file.parentFile.mkdirs(); file.writeText("x"); pass = passphrase; """{"restored":true,"birth_height":0}""" }
                }
                passphrase != pass -> """{"error":"BAD_PASSPHRASE"}"""
                cmd.firstOrNull() == "send" -> {
                    val preview = "--preview" in cmd
                    when {
                        !cmd[1].startsWith("rupr1") -> """{"error":"BAD_ADDRESS"}"""
                        Amount.parse(cmd[2])!! > payments.size * 1_200_000_000L -> """{"error":"INSUFFICIENT_FUNDS"}"""
                        preview -> """{"amount":"${cmd[2]}","fee":"0.00002000","total":"${Amount.format(Amount.parse(cmd[2])!! + 2000, java.util.Locale.ROOT, full = true).replace(",", "")}"}"""
                        else -> { sent += cmd[1] to (cmd[2] + if ("savings" in cmd) " from savings" else ""); """{"txid":"${"cd".repeat(32)}","state":"SEEN_BY_NETWORK","size":200,"fee":"0.00002000"}""" }
                    }
                }
                cmd == listOf("wallet", "savings") -> """{"height":5,"savings":"30.00000000","spendable":"30.00000000","pending_out":"0.00000000"}"""
                cmd == listOf("wallet", "savingskeys") -> """{"pairing":"rupxwatch1:regtest:0:0:${"ef".repeat(64)}","keys":2,"next":0}"""
                cmd == listOf("wallet", "mineaddress") -> """{"mining_key":"${"ab".repeat(32)}"}"""
                cmd == listOf("wallet", "address") -> """{"address":"rupr1qexample"}"""
                cmd == listOf("wallet", "balance") ->
                    """{"height":${5 + payments.size},"balance":"${payments.size * 12}.00000000","spendable":"0.00000000","pending_out":"0.00000000"}"""
                cmd == listOf("wallet", "history") -> payments.joinToString("\n") {
                    """{"txid":"$it","state":"CONFIRMED","confirmations":$confs,"direction":"in","height":${6 + payments.indexOf(it)},"amount":"12.00000000"}"""
                }
                else -> """{"error":"BAD_CONFIG"}"""
            }
        }
        var startOk = true
        var starts = 0
        override fun startNode(args: List<String>): Boolean { starts++; return startOk }
        override fun qr(text: String): QrMatrix? = null
        var mine: Triple<String, String, Int>? = null
        var hashes = 0L
        override fun mineStart(rpc: String, key: String, threads: Int): Boolean {
            if (mine != null) return false
            mine = Triple(rpc, key, threads)
            return true
        }
        override fun mineStop() { mine = null }
        override fun mineStatus() = longArrayOf(if (mine != null) 1 else 0, hashes, (mine?.third ?: 0).toLong(), hashes / 1000, 0)
    }

    class MemPrefs : Prefs {
        override var backedUp = false
        override var peer = ""
        override var theme = "brass"
        override var network = "regtest"
        override var notified = ""
        override var letConnect = true
    }

    private fun setup(): Triple<AppModel, FakeBridge, MemPrefs> {
        val dir = Files.createTempDirectory("rupx").toFile()
        val b = FakeBridge(dir)
        val prefs = MemPrefs()
        return Triple(AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined), b, prefs)
    }

    @Test fun noAddressBeforeTheBackupPasses() = runBlocking {
        val (m, _, prefs) = setup()
        m.start()
        assertEquals(Screen.Welcome, m.screen)
        m.create("short", "short")
        assertEquals("pass_short", m.error)
        m.create("long enough", "different!")
        assertEquals("pass_differ", m.error)
        m.create("long enough", "long enough")
        assertEquals(Screen.Backup, m.screen)
        assertEquals(words, m.words)
        m.go(Screen.Receive) // refused: the backup is not checked yet
        m.go(Screen.Home)
        assertEquals(Screen.Backup, m.screen)
        m.wroteThemDown()
        val quiz = (m.screen as Screen.Quiz).quiz
        assertNull(m.error)
        m.checkQuiz(quiz, listOf("w1", "w2", "w3").let { if (quiz.positions == listOf(0, 1, 2)) listOf("x", "y", "z") else it })
        assertEquals("quiz_wrong", m.error)
        assertFalse(prefs.backedUp)
        m.checkQuiz(quiz, quiz.positions.map { words[it] })
        assertEquals(Screen.Home, m.screen)
        assertTrue(prefs.backedUp)
        assertNull(m.words) // the words are gone from memory once checked
        m.go(Screen.Receive)
        assertEquals(Screen.Receive, m.screen)
    }

    @Test fun miningPaysTheWalletsMiningKeyAndReportsItsRate() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore((m.screen as Screen.RestorePass).words, "long enough", "long enough")
        m.changeMineThreads(-5, 8)
        assertEquals(1, m.mineThreads)
        m.changeMineThreads(+2, 8)
        m.startMining()
        val (rpc, key, threads) = b.mine!!
        assertTrue(rpc.endsWith("/regtest/rpc.sock"))
        assertEquals("ab".repeat(32), key)
        assertEquals(3, threads)
        m.pollMining(1_000)
        b.hashes = 2_000
        m.pollMining(5_000)
        assertEquals(500.0, m.hashRate, 0.01) // 2000 hashes in 4 s
        assertEquals(2L, m.mining!!.blocks)
        m.stopMining()
        assertFalse(m.mining!!.on)
        assertEquals(0.0, m.hashRate, 0.0)
    }

    @Test fun sendShowsTheFeeFirstAndSendsOnlyOnConfirm() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        b.payments += "aa" // 12 RUPX
        m.go(Screen.Send) // locked: refused
        assertEquals(Screen.Welcome, m.screen)
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "long enough", "long enough")
        m.go(Screen.Send)
        assertEquals(Screen.Send, m.screen)

        m.sendTo = "rupr1qfriend"
        m.sendAmount = "abc"
        m.reviewSend()
        assertEquals("AMOUNT_RANGE", m.error)
        m.sendAmount = "0"
        m.reviewSend()
        assertEquals("AMOUNT_RANGE", m.error)
        m.sendAmount = "1,5" // a comma decimal mark is read as one
        m.reviewSend()
        val c = m.screen as Screen.ConfirmSend
        assertEquals(150_000_000L, c.amount)
        assertEquals(2_000L, c.fee)
        assertEquals(150_002_000L, c.total)
        assertTrue(b.sent.isEmpty()) // nothing sent yet

        m.back()
        assertEquals(Screen.Send, m.screen)
        assertEquals("1,5", m.sendAmount) // the form is kept
        m.reviewSend()
        m.confirmSend(m.screen as Screen.ConfirmSend)
        assertEquals(listOf("rupr1qfriend" to "1.50000000"), b.sent)
        assertEquals(Screen.Home, m.screen)
        assertEquals("sent", m.notice)
        assertEquals("", m.sendAmount)
    }

    /** The desktop strong box's request (pasted or scanned text) pays from savings, after the same check screen. */
    @Test fun aDesktopSpendRequestPaysFromSavingsOnlyAfterTheCheckScreen() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        b.payments += "aa"
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "long enough", "long enough")
        m.go(Screen.PairComputer)
        m.loadPairing()
        assertTrue(m.pairing!!.startsWith("rupxwatch1:regtest:"))
        m.go(Screen.Send)
        m.enterSendTo("rupx:rupr1qshop?amount=2.50000000&from=savings")
        assertEquals("rupr1qshop", m.sendTo)
        assertEquals("2.5", m.sendAmount)
        assertTrue(m.sendFromSavings)
        m.reviewSend()
        val c = m.screen as Screen.ConfirmSend
        assertTrue(c.fromSavings)
        assertTrue(b.sent.isEmpty()) // nothing moves before "Send now"
        m.confirmSend(c)
        assertEquals(listOf("rupr1qshop" to "2.50000000 from savings"), b.sent)
        assertFalse(m.sendFromSavings)
        m.enterSendTo("rupr1qfriend") // a plain address is a plain payment from spending
        assertFalse(m.sendFromSavings)
        m.enterSendTo("rupx:rupr1qshop?amount=9999.00000000&from=savings")
        m.loadSavings()
        assertTrue(m.savingsShort) // said under the amount, Review off, before anything is asked of the wallet
        m.reviewSend()
        assertEquals("SAVINGS_INSUFFICIENT_FUNDS", m.error) // says savings, not "ready to spend"
    }

    @Test fun sendRefusesBadAddressesAndTooMuch() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        b.payments += "aa"
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "long enough", "long enough")
        m.go(Screen.Send)
        m.sendTo = "bc1qsomethingelse"
        m.sendAmount = "1"
        m.reviewSend()
        assertEquals("BAD_ADDRESS", m.error)
        assertEquals(Screen.Send, m.screen)
        m.sendTo = "rupr1qfriend"
        m.sendAmount = "13"
        m.reviewSend()
        assertEquals("INSUFFICIENT_FUNDS", m.error)
        m.sendAmount = "1.123456789" // more than 8 decimals
        m.reviewSend()
        assertEquals("AMOUNT_RANGE", m.error)
        assertTrue(b.sent.isEmpty())
    }

    @Test fun miningWaitsForPowerAndCoolness() {
        val ok = PowerState(plugged = true, level = 80, tempC = 30.0)
        assertNull(miningPause(ok, mining = false, peers = 1))
        assertEquals("pause_unplugged", miningPause(ok.copy(plugged = false), mining = true, peers = 1))
        assertEquals("pause_battery", miningPause(ok.copy(level = 27), mining = false, peers = 1)) // starts only from 30 %
        assertNull(miningPause(ok.copy(level = 27), mining = true, peers = 1)) // keeps going down to 25 %
        assertEquals("pause_battery", miningPause(ok.copy(level = 24), mining = true, peers = 1))
        assertEquals("pause_hot", miningPause(ok.copy(tempC = 40.0), mining = true, peers = 1))
        assertEquals("pause_hot", miningPause(ok.copy(tempC = 38.0), mining = false, peers = 1)) // resumes under 37 °C
        assertNull(miningPause(ok.copy(tempC = 38.0), mining = true, peers = 1))
        // Alone, a phone would mine a chain of its own that the network later throws away.
        assertEquals("pause_no_peers", miningPause(ok, mining = true, peers = 0))
        assertEquals("pause_no_peers", miningPause(ok, mining = false, peers = null)) // node not answering
        assertEquals("pause_unplugged", miningPause(ok.copy(plugged = false), mining = false, peers = 0)) // the fix the user can make comes first
    }

    @Test fun miningPausesWhenUnpluggedAndResumesWhenPluggedIn() = runBlocking {
        val dir = Files.createTempDirectory("rupx").toFile()
        val b = FakeBridge(dir)
        var power = PowerState(plugged = true, level = 80, tempC = 30.0)
        val m = AppModel(Wallet(b, dir), MemPrefs(), Dispatchers.Unconfined, power = { power })
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "long enough", "long enough")
        m.startMining()
        assertNotNull(b.mine)
        power = power.copy(plugged = false)
        m.guardTick()
        assertNull(b.mine) // stopped
        assertTrue(m.mineWanted) // but still wanted
        assertEquals("pause_unplugged", m.minePause)
        power = power.copy(plugged = true)
        m.guardTick()
        assertNotNull(b.mine)
        assertNull(m.minePause)
        b.peers = 0
        m.guardTick()
        assertNull(b.mine)
        assertEquals("pause_no_peers", m.minePause)
        b.peers = 2
        m.guardTick()
        assertNotNull(b.mine)
        m.stopMining()
        assertNull(b.mine)
        assertFalse(m.mineWanted)
        m.guardTick()
        assertNull(b.mine) // stays off
    }

    @Test fun switchingNetworkTakesEffectOnRestart() = runBlocking {
        val (m, _, prefs) = setup()
        m.start()
        m.setNetwork("testnet")
        assertEquals("testnet", prefs.network)
        assertEquals("network_restart", m.notice)
        assertEquals(Network.TESTNET, Network.named("testnet"))
        assertEquals(Network.REGTEST, Network.named("regtest"))
        assertEquals(Network.TESTNET, Network.named("mainnet")) // no mainnet before its genesis block exists
        assertEquals(listOf("mainnet", "testnet", "regtest"), Network.ALL.map { it.dirName })
    }

    /** Must not break: a payment notifies once when seen, never for history on the first load, never again after a restart. */
    @Test fun paymentNotesSurviveARestartWithoutRepeating() = runBlocking {
        val dir = Files.createTempDirectory("rupx").toFile()
        val b = FakeBridge(dir)
        val prefs = MemPrefs()
        val got = mutableListOf<Pair<Note, String>>()
        val m = AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined, onNotes = { l -> got += l.map { (it as Post.One).note to it.payment.txid } })
        m.start()
        m.restoreWords(words.joinToString(" "))
        b.payments += "old" // already in the wallet when it first loads
        m.restore((m.screen as Screen.RestorePass).words, "long enough", "long enough")
        m.refresh()
        assertEquals(emptyList<Any>(), got)
        b.payments += "new"
        m.refresh()
        assertEquals(listOf(Note.RECEIVED_SEEN to "new"), got)
        m.refresh()
        assertEquals(1, got.size)

        val again = AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined, onNotes = { l -> got += l.map { (it as Post.One).note to it.payment.txid } })
        again.start()
        again.unlock("long enough")
        again.refresh()
        assertEquals(1, got.size) // the restart says nothing again
    }

    /** Seen while unlocked, 6 blocks reached while the app was closed: told after the next unlock. */
    @Test fun aPendingConfirmationFiresAfterALaterUnlock() = runBlocking {
        val dir = Files.createTempDirectory("rupx").toFile()
        val b = FakeBridge(dir)
        val prefs = MemPrefs()
        val got = mutableListOf<Pair<Note, String>>()
        val m = AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined, onNotes = { l -> got += l.map { (it as Post.One).note to it.payment.txid } })
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore((m.screen as Screen.RestorePass).words, "long enough", "long enough")
        m.refresh()
        b.payments += "p"
        m.refresh()
        assertEquals(listOf(Note.RECEIVED_SEEN to "p"), got)

        b.confs = 6 // the app was closed (locked) while the blocks came
        val again = AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined, onNotes = { l -> got += l.map { (it as Post.One).note to it.payment.txid } })
        again.start()
        again.refresh() // locked: nothing can be read yet
        assertEquals(1, got.size)
        again.unlock("long enough")
        again.refresh()
        assertEquals(listOf(Note.RECEIVED_SEEN to "p", Note.RECEIVED_CONFIRMED to "p"), got)
    }

    @Test fun theMiningLineAndWakeLockFollowTheMiner() = runBlocking {
        val (m, _, _) = setup()
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore((m.screen as Screen.RestorePass).words, "long enough", "long enough")
        assertEquals(MineLine.NONE, mineLine(m.mining, m.mineWanted))
        m.startMining()
        assertEquals(MineLine.MINING, mineLine(m.mining, m.mineWanted))
        assertTrue(mineLine(m.mining, m.mineWanted).wakeLock)
        m.stopAll()
        assertEquals(MineLine.NONE, mineLine(m.mining, m.mineWanted))
        assertFalse(mineLine(m.mining, m.mineWanted).wakeLock)
        assertEquals(MineLine.PAUSED, mineLine(Mining(false, 0, 0, 0, 0), wanted = true)) // paused: no wake lock
        assertFalse(MineLine.PAUSED.wakeLock)
    }

    @Test fun stopEndsMinerAndNodeAndOpeningAgainBringsItBack() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore((m.screen as Screen.RestorePass).words, "long enough", "long enough")
        m.startMining()
        assertTrue(b.mine != null)
        m.stopAll()
        assertNull(b.mine)
        assertFalse(m.mineWanted)
        assertFalse(m.nodeUp)
        assertTrue(b.calls.last().last() == "stop")
        m.serviceTick() // a stopped node is left alone
        assertFalse(m.nodeUp)
        m.resumeNode()
        assertTrue(m.nodeUp)
    }

    @Test fun aFailedNodeStartIsRetriedUnlessTheUserStopped() = runBlocking {
        val dir = Files.createTempDirectory("rupx").toFile()
        val b = FakeBridge(dir)
        b.startOk = false
        val m = AppModel(Wallet(b, dir), MemPrefs(), Dispatchers.Unconfined)
        m.start()
        assertFalse(m.nodeUp)
        m.serviceTick(0) // tried again at once, fails, waits 15 s
        m.serviceTick(10_000)
        assertEquals(2, b.starts)
        m.serviceTick(15_000) // fails again: now waits 30 s
        assertEquals(3, b.starts)
        m.serviceTick(40_000)
        assertEquals(3, b.starts)
        b.startOk = true
        m.serviceTick(45_000)
        assertTrue(m.nodeUp)
        m.stopAll()
        m.serviceTick(1_000_000) // Stop wins: no restart behind the user's back
        assertFalse(m.nodeUp)
        assertEquals(4, b.starts)
        m.resumeNode()
        assertTrue(m.nodeUp)
    }

    /** In the background (a 15 s tick) a payment waiting for a block is read within ~20 s, not 2 minutes. */
    @Test fun historyIsReadAgainByTimeNotPollCount() = runBlocking {
        val dir = Files.createTempDirectory("rupx").toFile()
        val b = FakeBridge(dir)
        var now = 0L
        val m = AppModel(Wallet(b, dir), MemPrefs(), Dispatchers.Unconfined, clock = { now })
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore((m.screen as Screen.RestorePass).words, "long enough", "long enough")
        m.refresh()
        fun reads() = b.calls.count { it.drop(2) == listOf("wallet", "history") }
        val first = reads()
        now += 15_000
        m.serviceTick()
        assertEquals(first, reads()) // same height, 15 s: not yet
        now += 15_000
        m.serviceTick()
        assertEquals(first + 1, reads()) // 30 s: read again
    }

    @Test fun anUnfinishedBackupIsDiscardedOnRestart() = runBlocking {
        val (m, b, prefs) = setup()
        m.start()
        m.create("long enough", "long enough") // then the app is killed before the quiz
        val dir = File(b.calls.first()[1].removePrefix("-datadir=")).parentFile
        val again = AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined)
        again.start()
        assertEquals(Screen.Welcome, again.screen)
        assertEquals("unfinished_backup", again.notice)
        assertFalse(again.wallet.exists())
        assertEquals(1, again.wallet.dir.listFiles { f -> f.name.startsWith("wallet.dat.unbacked-") }!!.size) // set aside, not deleted
    }

    @Test fun restoreThenUnlockAfterRestart() = runBlocking {
        val (m, b, prefs) = setup()
        m.start()
        m.restoreWords("only three words")
        assertEquals("need_24", m.error)
        m.restoreWords(words.joinToString("  \n"))
        val w = (m.screen as Screen.RestorePass).words
        m.restore(w, "long enough", "long enough")
        assertEquals(Screen.Home, m.screen)
        assertTrue(prefs.backedUp)

        val dir = File(b.calls.first()[1].removePrefix("-datadir=")).parentFile
        val again = AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined)
        again.start()
        assertEquals(Screen.Unlock, again.screen)
        again.go(Screen.Home) // locked: no passphrase yet
        assertEquals(Screen.Unlock, again.screen)
        again.unlock("wrong passphrase")
        assertEquals("BAD_PASSPHRASE", again.error)
        again.unlock("long enough")
        assertEquals(Screen.Home, again.screen)
        assertEquals("rupr1qexample", again.address)
    }

    @Test fun theWalletIsReadAgainOnlyWhenABlockArrives() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "long enough", "long enough")
        m.refresh()
        val reads = { b.calls.count { it.drop(2).take(2) == listOf("wallet", "balance") } }
        val first = reads()
        repeat(3) { m.refresh() } // same height: only getinfo, no decrypt
        assertEquals(first, reads())
        b.payments += "cc" // a new block
        m.refresh()
        assertEquals(first + 1, reads())
    }

    @Test fun stillArrivingNeverExceedsTheBalanceWhileBlocksPourIn() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "long enough", "long enough")
        b.blockDuringEachRead = true
        repeat(3) {
            b.payments += "x$it"
            m.refresh()
            assertTrue("arriving ${m.arriving} > total ${m.balance?.total}", m.arriving <= m.balance!!.total)
        }
    }

    @Test fun aPaymentOpensWithItsBlockAndTxid() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        b.payments += "aa"
        b.payments += "bb"
        m.go(Screen.PaymentDetail("aa")) // locked: refused
        assertEquals(Screen.Welcome, m.screen)
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "long enough", "long enough")
        m.refresh()
        val aa = m.history.first { it.txid == "aa" }
        assertEquals(6, aa.height)
        assertNull(aa.fee) // received: the sender paid the fee
        m.go(Screen.PaymentDetail("aa"))
        assertEquals(Screen.PaymentDetail("aa"), m.screen)
        m.back()
        assertEquals(Screen.Home, m.screen)
    }

    @Test fun aNewPaymentIsCelebratedButNotTheOldOnes() = runBlocking {
        val (m, b, _) = setup()
        m.start()
        b.payments += "aa"
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "long enough", "long enough")
        m.refresh()
        assertNull(m.justReceived) // first load: already there, nothing to celebrate
        assertEquals(1_200_000_000L, m.balance?.total)
        b.payments += "bb"
        m.refresh()
        assertNotNull(m.justReceived)
        assertEquals("bb", m.justReceived?.txid)
        assertEquals(2_400_000_000L, m.balance?.total)
        assertEquals(listOf("bb", "aa"), m.history.map { it.txid }) // newest first
    }

    @Test fun forgotPassphraseRestoresFromWordsAndKeepsTheOldFile() = runBlocking {
        val (m, b, prefs) = setup()
        m.start()
        m.restoreWords(words.joinToString(" "))
        m.restore(words, "first passphrase", "first passphrase")
        val dir = File(b.calls.first()[1].removePrefix("-datadir=")).parentFile
        val again = AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined)
        again.start()
        assertEquals(Screen.Unlock, again.screen)
        again.go(Screen.RestoreWords)
        again.back()
        assertEquals(Screen.Unlock, again.screen) // back returns to Unlock, not Welcome
        again.go(Screen.RestoreWords)
        again.restoreWords(words.joinToString(" "))
        again.restore(words, "new passphrase", "new passphrase")
        assertNull(again.error)
        assertEquals(Screen.Home, again.screen)
        val kept = File(dir, "regtest").listFiles { f -> f.name.startsWith("wallet.dat.old-") }!!
        assertEquals(1, kept.size) // the old file is set aside, never deleted
        assertTrue(again.wallet.exists())
    }

    @Test fun aFailedRestorePutsTheOldWalletBack() = runBlocking {
        val (m, b, prefs) = setup()
        m.start()
        m.restore(words, "first passphrase", "first passphrase")
        val dir = File(b.calls.first()[1].removePrefix("-datadir=")).parentFile
        val again = AppModel(Wallet(b, dir), prefs, Dispatchers.Unconfined)
        again.start()
        again.restore(words.take(23) + "bad bad", "new passphrase", "new passphrase")
        assertEquals("BAD_MNEMONIC", again.error)
        assertTrue(again.wallet.exists())
        assertEquals(0, File(dir, "regtest").listFiles { f -> f.name.startsWith("wallet.dat.old-") }!!.size)
    }
}
