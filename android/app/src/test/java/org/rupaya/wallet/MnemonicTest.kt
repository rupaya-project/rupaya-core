package org.rupaya.wallet

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class MnemonicTest {
    private val list = File("src/main/assets/bip39_english.txt").readLines()
    private val m = Mnemonic(list)

    @Test fun theListIsTheVendoredOne() {
        val c = File("../../vendor/trezor-crypto/bip39_english.c").readText()
        assertEquals(Regex("\"([a-z]+)\"").findAll(c.substringAfter("BIP39_WORDLIST_ENGLISH")).map { it.groupValues[1] }.toList(), list)
    }

    @Test fun checksumAndUnknownWords() {
        // BIP39 test vector: 32 zero bytes of entropy
        val ok = (List(23) { "abandon" } + "art")
        assertTrue(m.valid(ok))
        assertFalse(m.valid(List(23) { "abandon" } + "zoo")) // known words, wrong checksum
        val typo = ok.toMutableList().also { it[6] = "abandn" }
        assertEquals(listOf(6), m.unknown(typo))
        assertFalse(m.valid(typo))
        assertTrue(m.valid(ok.map { it.uppercase() }))
        // BIP39 test vector: 32 bytes of 0x7f, so a defect that reads the entropy as zeros fails
        assertTrue(m.valid("legal winner thank year wave sausage worth useful legal winner thank year wave sausage worth useful legal winner thank year wave sausage worth title".split(" ")))
    }
}
