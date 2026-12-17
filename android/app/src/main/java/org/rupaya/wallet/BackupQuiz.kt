package org.rupaya.wallet

import kotlin.random.Random

/** Three of the 24 words asked back before the wallet may receive (design section 2, Safety). */
class BackupQuiz(private val words: List<String>, val positions: List<Int>) {
    init {
        require(words.size == 24) { "a backup has 24 words" }
        require(positions.size == 3 && positions.toSet().size == 3 && positions.all { it in 0..23 }) {
            "three different positions"
        }
    }

    /** Passes only when every answer is the word at its position (spaces and case ignored). */
    fun check(answers: List<String>): Boolean =
        answers.size == 3 && positions.indices.all { words[positions[it]].equals(answers[it].trim(), ignoreCase = true) }

    companion object {
        fun create(words: List<String>, random: Random = Random.Default): BackupQuiz =
            BackupQuiz(words, (0..23).shuffled(random).take(3).sorted())
    }
}
