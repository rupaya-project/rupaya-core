package org.rupaya.wallet

/**
 * What the desktop hands the phone: who to pay, how much, out of savings. The phone checks it against its
 * own wallet and signs; this computer never can. Plain text so any QR reader shows a person what it says.
 */
object SpendRequest {
    fun encode(address: String, paisa: Long): String = "rupx:$address?amount=${Amount.cli(paisa)}&from=savings"

    /** (address, paisa) or null if this is not a savings spend request. */
    fun decode(text: String): Pair<String, Long>? {
        val m = Regex("""^rupx:([a-z0-9]+)\?amount=([0-9]+(?:\.[0-9]{1,8})?)&from=savings$""").matchEntire(text.trim()) ?: return null
        val paisa = Amount.parse(m.groupValues[2]) ?: return null
        return if (paisa > 0) m.groupValues[1] to paisa else null
    }
}
