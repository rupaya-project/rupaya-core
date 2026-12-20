package org.rupaya.wallet

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Each payment notifies once per stage, never for old history, never twice, never backwards. */
class NotesTest {
    private fun inc(id: String, conf: Int, state: String = if (conf > 0) "CONFIRMED" else "SEEN_BY_NETWORK") =
        Payment(id, true, 1_000, state, conf)
    private fun out(id: String, conf: Int) = Payment(id, false, 500, if (conf > 0) "CONFIRMED" else "SEEN_BY_NETWORK", conf)
    private fun mined(id: String, conf: Int, height: Int) = Payment(id, true, 1_200_000_000, "CONFIRMED", conf, height, mined = true)
    private fun kinds(l: List<Pair<Note, Payment>>) = l.map { it.first to it.second.txid }

    @Test fun firstLoadIsSilent() {
        val n = PaymentNotes("")
        assertEquals(emptyList<Pair<Note, String>>(), kinds(n.update(listOf(inc("a", 0), inc("b", 3), out("c", 0), mined("d", 1, 9)))))
        // ... and what it held then is not news later either.
        assertEquals(emptyList<Pair<Note, String>>(), kinds(n.update(listOf(inc("a", 0), inc("b", 3), out("c", 0), mined("d", 2, 9)))))
    }

    @Test fun receivedSeenThenConfirmedOnce() {
        val n = PaymentNotes("")
        n.update(emptyList())
        assertEquals(listOf(Note.RECEIVED_SEEN to "a"), kinds(n.update(listOf(inc("a", 0)))))
        assertEquals(emptyList<Any>(), n.update(listOf(inc("a", 1))))
        assertEquals(emptyList<Any>(), n.update(listOf(inc("a", 5))))
        assertEquals(listOf(Note.RECEIVED_CONFIRMED to "a"), kinds(n.update(listOf(inc("a", 6)))))
        assertEquals(emptyList<Any>(), n.update(listOf(inc("a", 7))))
        // A reorg lowers the count: the stage never goes back, so nothing is said again.
        assertEquals(emptyList<Any>(), n.update(listOf(inc("a", 0))))
        assertEquals(emptyList<Any>(), n.update(listOf(inc("a", 6))))
    }

    @Test fun neverTwiceAfterRestart() {
        val n = PaymentNotes("")
        n.update(emptyList())
        assertEquals(1, n.update(listOf(inc("a", 0))).size)
        val again = PaymentNotes(n.saved) // the app restarted with what was stored
        assertEquals(emptyList<Any>(), again.update(listOf(inc("a", 2))))
        assertEquals(listOf(Note.RECEIVED_CONFIRMED to "a"), kinds(again.update(listOf(inc("a", 6)))))
        val third = PaymentNotes(again.saved)
        assertEquals(emptyList<Any>(), third.update(listOf(inc("a", 9))))
    }

    @Test fun jumpStraightToSixGivesOneNote() {
        val n = PaymentNotes("")
        n.update(emptyList())
        assertEquals(listOf(Note.RECEIVED_CONFIRMED to "a"), kinds(n.update(listOf(inc("a", 8)))))
    }

    @Test fun sentConfirmedAndBlockFound() {
        val n = PaymentNotes("")
        n.update(emptyList())
        assertEquals(emptyList<Any>(), n.update(listOf(out("s", 0)))) // the user just sent it: not news
        assertEquals(listOf(Note.SENT_CONFIRMED to "s"), kinds(n.update(listOf(out("s", 1)))))
        assertEquals(emptyList<Any>(), n.update(listOf(out("s", 6))))
        val found = n.update(listOf(out("s", 6), mined("m", 1, 4213)))
        assertEquals(listOf(Note.BLOCK_FOUND to "m"), kinds(found))
        assertEquals(4213, found[0].second.height)
        assertEquals(emptyList<Any>(), n.update(listOf(mined("m", 6, 4213)))) // a block reward is never "coins received"
    }

    @Test fun failedAndOldAreIgnored() {
        val n = PaymentNotes("")
        n.update(emptyList())
        assertEquals(emptyList<Any>(), n.update(listOf(inc("f", 0, "FAILED"), inc("old", 500))))
        // Deep, finished entries are forgotten from storage, and stay silent.
        assertEquals(1, n.update(listOf(inc("a", 6))).size)
        n.update(listOf(inc("a", 101)))
        assertFalse("a:" in n.saved)
        assertEquals(emptyList<Any>(), PaymentNotes(n.saved).update(listOf(inc("a", 102))))
    }

    @Test fun listenOnlyOnWifiWhileChargingWithTheSettingOn() {
        assertTrue(shouldListen(Network.TESTNET, wifi = true, unmetered = true, charging = true, allowed = true))
        assertFalse(shouldListen(Network.TESTNET, wifi = false, unmetered = true, charging = true, allowed = true)) // mobile data
        assertFalse(shouldListen(Network.TESTNET, wifi = true, unmetered = false, charging = true, allowed = true)) // metered hotspot
        assertFalse(shouldListen(Network.TESTNET, wifi = true, unmetered = true, charging = false, allowed = true))
        assertFalse(shouldListen(Network.TESTNET, wifi = true, unmetered = true, charging = true, allowed = false))
        assertFalse(shouldListen(Network.REGTEST, wifi = true, unmetered = true, charging = true, allowed = true))
    }

    @Test fun switchWaitsTwoMinutesOfTheSameWish() {
        val s = ListenSwitch()
        assertFalse(s.due(want = true, listening = false, nowMs = 0))
        assertFalse(s.due(want = true, listening = false, nowMs = 119_999))
        assertTrue(s.due(want = true, listening = false, nowMs = 120_000))
        // A blip resets the wait.
        assertFalse(s.due(want = false, listening = true, nowMs = 200_000))
        assertFalse(s.due(want = true, listening = true, nowMs = 250_000))
        assertFalse(s.due(want = false, listening = true, nowMs = 260_000))
        assertFalse(s.due(want = false, listening = true, nowMs = 379_999))
        assertTrue(s.due(want = false, listening = true, nowMs = 380_000))
    }

    @Test fun anotherWifiRestartsTheNodeToo() {
        val s = ListenSwitch()
        assertFalse(s.due(true, true, 0, "192.168.1.1", "192.168.1.1")) // same router: nothing to do
        assertFalse(s.due(true, true, 1_000, "10.0.0.1", "192.168.1.1")) // moved to the office Wi-Fi
        assertTrue(s.due(true, true, 121_000, "10.0.0.1", "192.168.1.1"))
        assertFalse(s.due(false, false, 200_000, null, null))
    }

    @Test fun aPaymentToYourselfIsNotReceived() {
        val n = PaymentNotes("")
        n.update(emptyList())
        // Either order: the in side of a self-transfer is never "coins arriving".
        assertEquals(emptyList<Any>(), n.update(listOf(inc("self", 0), out("self", 0))))
        assertEquals(emptyList<Any>(), n.update(listOf(out("self2", 0), inc("self2", 0))))
        assertEquals(listOf(Note.SENT_CONFIRMED to "self"), kinds(n.update(listOf(inc("self", 6), out("self", 6)))))
    }

    @Test fun nodeArguments() {
        // Testnet with no peer set: the compiled-in seeds, nothing opened.
        assertEquals(listOf("-nolisten", "-natpmp=0"), nodeArgs("", light = false, listen = false, gateway = "192.168.1.1"))
        assertEquals(listOf("-natgw=192.168.1.1", "-natlifetime=1200"), nodeArgs("", light = false, listen = true, gateway = "192.168.1.1"))
        assertEquals(listOf("-natpmp=0", "-connect=10.0.2.2:27865"), nodeArgs("10.0.2.2:27865", light = false, listen = true, gateway = null))
        assertEquals(Network.TESTNET.defaultPeer, "")
    }

    @Test fun blocksGoIntoOneNotificationThatCounts() {
        val g = Grouper()
        val first = g.group(listOf(Note.BLOCK_FOUND to mined("b383", 1, 383)))
        assertEquals(listOf(Post.Blocks(mined("b383", 1, 383), 1)), first)
        val burst = g.group((384..388).map { Note.BLOCK_FOUND to mined("b$it", 1, it) })
        assertEquals(1, burst.size)
        assertEquals(388, (burst[0] as Post.Blocks).latest.height)
        assertEquals(6, (burst[0] as Post.Blocks).sinceOpened)
        g.opened()
        assertEquals(1, (g.group(listOf(Note.BLOCK_FOUND to mined("b389", 1, 389)))[0] as Post.Blocks).sinceOpened)
    }

    @Test fun burstsOfOneKindBecomeASummary() {
        val g = Grouper()
        val three = (1..3).map { Note.RECEIVED_SEEN to inc("r$it", 0) }
        assertEquals(3, g.group(three).filterIsInstance<Post.One>().size)
        val four = (1..4).map { Note.RECEIVED_SEEN to inc("r$it", 0) } + (Note.SENT_CONFIRMED to out("s", 1))
        assertEquals(listOf(Post.Summary(Note.RECEIVED_SEEN, 4), Post.One(Note.SENT_CONFIRMED, out("s", 1))), g.group(four))
    }
}
