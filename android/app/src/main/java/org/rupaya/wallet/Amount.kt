package org.rupaya.wallet

import java.text.DecimalFormatSymbols
import java.util.Locale

/** RUPX amounts as exact integers of paisa (1 RUPX = 100,000,000 paisa); never floating point. */
object Amount {
    const val PAISA_PER_RUPX = 100_000_000L

    /** "12.50000000" (as rupx-cli prints it) -> paisa. Null if it is not that shape. */
    fun parse(s: String): Long? {
        val m = Regex("""^(\d{1,11})(?:\.(\d{1,8}))?$""").matchEntire(s.trim()) ?: return null
        val whole = m.groupValues[1].toLong()
        val frac = m.groupValues[2].padEnd(8, '0').ifEmpty { "0" }.toLong()
        return whole * PAISA_PER_RUPX + frac
    }

    /** What a person types: "1.5" or "1,5" (one decimal mark, either kind), no grouping. Null if not that. */
    fun parseInput(s: String): Long? {
        val t = s.trim()
        if (t.count { it == '.' || it == ',' } > 1) return null // "1,000.5": grouping is ambiguous, refuse it
        return parse(t.replace(',', '.'))
    }

    /** paisa -> "1.50000000", the form rupx-cli reads. */
    fun cli(paisa: Long): String = "${paisa / PAISA_PER_RUPX}.${(paisa % PAISA_PER_RUPX).toString().padStart(8, '0')}"

    /**
     * Only the digits needed ("10.5", "12", "0.00000001"), grouped and with the digits, decimal
     * mark and grouping of the chosen language. full = all 8 decimals.
     */
    fun format(paisa: Long, locale: Locale = Locale.getDefault(), full: Boolean = false): String {
        val sym = DecimalFormatSymbols.getInstance(locale)
        val neg = paisa < 0
        val p = if (neg) -paisa else paisa
        val whole = (p / PAISA_PER_RUPX).toString()
        var frac = (p % PAISA_PER_RUPX).toString().padStart(8, '0')
        if (!full) frac = frac.trimEnd('0')
        val grouped = StringBuilder()
        whole.forEachIndexed { i, c ->
            if (i > 0 && (whole.length - i) % 3 == 0) grouped.append(sym.groupingSeparator)
            grouped.append(c)
        }
        val text = if (frac.isEmpty()) grouped.toString() else "$grouped${sym.decimalSeparator}$frac"
        val digits = text.map { c -> if (c in '0'..'9') sym.zeroDigit + (c - '0') else c }.joinToString("")
        return (if (neg) "-" else "") + digits
    }
}
