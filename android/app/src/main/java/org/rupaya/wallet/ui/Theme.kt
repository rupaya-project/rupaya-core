package org.rupaya.wallet.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import org.rupaya.wallet.R

/** Three looks behind one switch (Settings): Rupaya indigo (the brand, default), a warm dark ledger, and parchment for bright sunlight. */
@Immutable
data class Palette(
    val bg: Color, val panel: Color, val ink: Color, val mute: Color, val accent: Color,
    val onAccent: Color, val danger: Color, val good: Color, val rule: Color, val dark: Boolean,
    /** The colour the Rupaya icon is drawn in on this look's background. */
    val logo: Color,
)

/** Built on the brand indigo #231861 from "Rupaya Logo Files"; lavender carries actions on the dark field. */
val Indigo = Palette(
    bg = Color(0xFF0F0B24), panel = Color(0xFF1A1440), ink = Color(0xFFEFECFB), mute = Color(0xFFA8A1CF),
    accent = Color(0xFFB9B0FF), onAccent = Color(0xFF140F33), danger = Color(0xFFEF7A72), good = Color(0xFF6FD39A),
    rule = Color(0xFF2F2766), dark = true, logo = Color.White,
)

val Brass = Palette(
    bg = Color(0xFF1F1611), panel = Color(0xFF2B1F17), ink = Color(0xFFF0E4CF), mute = Color(0xFFB7A78C),
    accent = Color(0xFFC9A24D), onAccent = Color(0xFF1F1611), danger = Color(0xFFC0544F), good = Color(0xFF6FAE86),
    rule = Color(0xFF4A3828), dark = true, logo = Color(0xFFC9A24D),
)

val Parchment = Palette(
    bg = Color(0xFFF5EEDF), panel = Color(0xFFFFFAF0), ink = Color(0xFF221A12), mute = Color(0xFF6B5D4A),
    accent = Color(0xFF8A6418), onAccent = Color(0xFFFFFAF0), danger = Color(0xFF9E2F2A), good = Color(0xFF2F6B47),
    rule = Color(0xFFD9CBB0), dark = false, logo = Color(0xFF231861),
)

fun paletteFor(theme: String) = when (theme) {
    "brass" -> Brass
    "parchment" -> Parchment
    else -> Indigo
}

val LocalPalette = staticCompositionLocalOf { Indigo }

/** Brand type, bundled under res/font (SIL OFL, licences in assets/licenses). Barlow Semi Condensed is the free
 *  face closest to the DIN-like Rupaya wordmark; Barlow carries reading; JetBrains Mono keeps 0/O and 1/l apart
 *  in addresses and the 24 words. */
val Condensed = FontFamily(Font(R.font.barlow_sc_medium, FontWeight.Medium), Font(R.font.barlow_sc_semibold, FontWeight.SemiBold))
val Sans = FontFamily(
    Font(R.font.barlow_regular, FontWeight.Normal), Font(R.font.barlow_medium, FontWeight.Medium),
    Font(R.font.barlow_semibold, FontWeight.SemiBold),
)
val Mono = FontFamily(Font(R.font.jetbrains_mono, FontWeight.Normal))

object Type {
    /** The name set like the wordmark: capitals, condensed, opened up. */
    val wordmark = TextStyle(fontFamily = Condensed, fontWeight = FontWeight.SemiBold, fontSize = 44.sp, lineHeight = 48.sp, letterSpacing = 3.5.sp)
    val display = TextStyle(fontFamily = Condensed, fontWeight = FontWeight.SemiBold, fontSize = 32.sp, lineHeight = 38.sp, letterSpacing = 0.2.sp)
    /** The balance: tabular figures so digits do not jump while it syncs. */
    val hero = TextStyle(fontFamily = Condensed, fontWeight = FontWeight.SemiBold, fontSize = 60.sp, lineHeight = 64.sp, fontFeatureSettings = "tnum, lnum")
    val title = TextStyle(fontFamily = Condensed, fontWeight = FontWeight.Medium, fontSize = 23.sp, lineHeight = 29.sp, letterSpacing = 0.2.sp)
    val body = TextStyle(fontFamily = Sans, fontSize = 17.sp, lineHeight = 25.sp)
    val small = TextStyle(fontFamily = Sans, fontSize = 15.sp, lineHeight = 21.sp)
    val label = TextStyle(fontFamily = Sans, fontSize = 13.sp, lineHeight = 16.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 1.6.sp)
    val button = TextStyle(fontFamily = Sans, fontSize = 17.sp, lineHeight = 22.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 0.3.sp)
    val mono = TextStyle(fontFamily = Mono, fontSize = 15.sp, lineHeight = 24.sp)
}

/** Material parts we do not style by hand (text fields, dialogs) still get Barlow. */
private val materialType = androidx.compose.material3.Typography().run {
    copy(bodyLarge = bodyLarge.copy(fontFamily = Sans), bodyMedium = bodyMedium.copy(fontFamily = Sans),
        bodySmall = bodySmall.copy(fontFamily = Sans), labelLarge = labelLarge.copy(fontFamily = Sans, fontWeight = FontWeight.SemiBold),
        labelMedium = labelMedium.copy(fontFamily = Sans), labelSmall = labelSmall.copy(fontFamily = Sans),
        titleLarge = titleLarge.copy(fontFamily = Condensed), titleMedium = titleMedium.copy(fontFamily = Sans))
}

@Composable
fun RupayaTheme(theme: String, content: @Composable () -> Unit) {
    val p = paletteFor(theme)
    val scheme = if (p.dark) {
        darkColorScheme(primary = p.accent, onPrimary = p.onAccent, background = p.bg, surface = p.panel,
            onBackground = p.ink, onSurface = p.ink, error = p.danger, outline = p.rule)
    } else {
        lightColorScheme(primary = p.accent, onPrimary = p.onAccent, background = p.bg, surface = p.panel,
            onBackground = p.ink, onSurface = p.ink, error = p.danger, outline = p.rule)
    }
    CompositionLocalProvider(LocalPalette provides p) {
        MaterialTheme(colorScheme = scheme, typography = materialType, content = content)
    }
}
