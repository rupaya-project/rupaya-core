package org.rupaya.wallet.desktop

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import org.rupaya.wallet.NodeInfo

class DesktopTest {
    /** Honest status: "verified" only when every known header has its block checked and a peer is there. */
    @Test fun trustNeverClaimsVerifiedEarly() {
        assertEquals(Trust.STARTING, trustOf(null))
        assertEquals(Trust.CONNECTING, trustOf(NodeInfo(0, 0, 0)))
        assertEquals(Trust.CATCHING_UP, trustOf(NodeInfo(185, 186, 1)))
        assertEquals(Trust.CATCHING_UP, trustOf(NodeInfo(185, 186, 0)))
        assertEquals(Trust.CONNECTING, trustOf(NodeInfo(186, 186, 0))) // alone, it cannot know of newer blocks
        assertEquals(Trust.VERIFIED, trustOf(NodeInfo(186, 186, 1)))
    }

    /** The request the phone approves: exact paisa through text, nothing else accepted. */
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
