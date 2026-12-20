package org.rupaya.wallet

import java.security.MessageDigest

/**
 * The phone copies its pairing code with a short check on the end ("#" and 8 hex of SHA-256), so a code
 * that lost or changed a character on the way is refused instead of pairing with a wrong savings key.
 * A code with no check (typed from rupx-cli) is taken as it is.
 */
object PairingCode {
    fun check(code: String): String =
        MessageDigest.getInstance("SHA-256").digest(code.toByteArray()).take(4).joinToString("") { "%02x".format(it) }

    fun withCheck(code: String) = "$code#${check(code)}"

    /** The code to pair with, or null when its check does not match. */
    fun verified(text: String): String? {
        val t = text.trim()
        val i = t.lastIndexOf('#')
        if (i < 0) return t
        val code = t.substring(0, i)
        return if (check(code) == t.substring(i + 1).lowercase()) code else null
    }
}
