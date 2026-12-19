package org.rupaya.wallet

import java.security.MessageDigest

/** The BIP39 checks the core makes on restore (keys.c), run on the words screen so a wrong word shows before the passphrase. */
class Mnemonic(private val list: List<String>) {
    private val index = list.withIndex().associate { (i, w) -> w to i }

    /** 0-based positions of words that are not in the list. */
    fun unknown(words: List<String>): List<Int> = words.indices.filter { words[it].lowercase() !in index }

    /** True when all 24 words are known and the checksum (last 8 bits) matches SHA-256 of the 256-bit entropy. */
    fun valid(words: List<String>): Boolean {
        if (list.size != 2048 || words.size != 24 || unknown(words).isNotEmpty()) return false
        val bits = BooleanArray(264)
        words.forEachIndexed { w, s -> val v = index.getValue(s.lowercase()); for (b in 0 until 11) bits[w * 11 + b] = (v shr (10 - b)) and 1 == 1 }
        val entropy = ByteArray(32) { i -> (0 until 8).fold(0) { acc, b -> (acc shl 1) or (if (bits[i * 8 + b]) 1 else 0) }.toByte() }
        val check = (0 until 8).fold(0) { acc, b -> (acc shl 1) or (if (bits[256 + b]) 1 else 0) }
        return MessageDigest.getInstance("SHA-256").digest(entropy)[0].toInt() and 0xff == check
    }
}
