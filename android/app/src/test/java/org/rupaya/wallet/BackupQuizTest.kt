package org.rupaya.wallet

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.random.Random

class BackupQuizTest {
    private val words = (1..24).map { "word$it" }

    @Test fun passesOnlyOnTheRightWords() {
        val q = BackupQuiz(words, listOf(3, 10, 18))
        assertTrue(q.check(listOf("word4", "word11", "word19")))
        assertTrue(q.check(listOf(" Word4 ", "WORD11", "word19\n"))) // spaces and case do not matter
        assertFalse(q.check(listOf("word4", "word11", "word20"))) // one wrong
        assertFalse(q.check(listOf("word11", "word4", "word19"))) // right words, wrong places
        assertFalse(q.check(listOf("word4", "word11"))) // too few
        assertFalse(q.check(listOf("", "", "")))
    }

    @Test fun asksThreeDifferentPositions() {
        repeat(500) { seed ->
            val q = BackupQuiz.create(words, Random(seed))
            assertEquals(3, q.positions.toSet().size)
            assertTrue(q.positions.all { it in 0..23 })
            assertTrue(q.check(q.positions.map { words[it] }))
        }
    }

    @Test(expected = IllegalArgumentException::class) fun refusesAShortBackup() {
        BackupQuiz(words.take(12), listOf(0, 1, 2))
    }

    @Test(expected = IllegalArgumentException::class) fun refusesRepeatedPositions() {
        BackupQuiz(words, listOf(1, 1, 2))
    }

    @Test fun marksOnlyTheWrongAnswers() {
        val q = BackupQuiz(words, listOf(2, 9, 22))
        assertEquals(setOf(1), q.wrong(listOf(" WORD3 ", "nope", "word23")))
        assertEquals(emptySet<Int>(), q.wrong(listOf("word3", "word10", "word23")))
        assertEquals(setOf(2), q.wrong(listOf("word3", "word10")))
    }
}
