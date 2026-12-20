package org.rupaya.wallet

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.util.Locale

class AmountTest {
    @Test fun parsesWhatTheCliPrints() {
        assertEquals(1_250_000_000L, Amount.parse("12.50000000"))
        assertEquals(1L, Amount.parse("0.00000001"))
        assertEquals(100_000_000L * 100_000_000L, Amount.parse("100000000.00000000")) // the whole supply
        assertEquals(700_000_000L, Amount.parse("7"))
        assertEquals(150_000_000L, Amount.parse("1.5")) // a short fraction is tenths, not paisa (typed amounts, requests)
        assertNull(Amount.parse("1.123456789")) // more than 8 decimals is not a RUPX amount
        assertNull(Amount.parse("-1"))
        assertNull(Amount.parse("1e3"))
    }

    @Test fun showsOnlyTheDigitsNeeded() {
        val en = Locale.US
        assertEquals("10.5", Amount.format(1_050_000_000L, en))
        assertEquals("12", Amount.format(1_200_000_000L, en))
        assertEquals("0", Amount.format(0L, en))
        assertEquals("0.00000001", Amount.format(1L, en))
        assertEquals("1,234,567.5", Amount.format(123_456_750_000_000L, en))
        assertEquals("123,456", Amount.format(12_345_600_000_000L, en)) // no separator before the first digit
        assertEquals("-12.5", Amount.format(-1_250_000_000L, en))
        assertEquals("12.50000000", Amount.format(1_250_000_000L, en, full = true))
    }

    @Test fun followsTheChosenLanguage() {
        assertEquals("1.234,5", Amount.format(123_450_000_000L, Locale.GERMANY))
        val arab = Amount.format(1_050_000_000L, Locale.forLanguageTag("ar-EG-u-nu-arab"))
        assertEquals("١٠٫٥", arab) // Arabic-Indic digits and the Arabic decimal mark
    }

    @Test fun roundTripsEveryShape() {
        for (p in listOf(0L, 1L, 99_999_999L, 100_000_000L, 123_456_789_012L, 10_000_000_000_000_000L)) {
            assertEquals(p, Amount.parse(Amount.format(p, Locale.ROOT, full = true).replace(",", ""))) // display adds grouping; the CLI form has none
        }
    }
}
