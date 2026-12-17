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
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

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

object Type {
    val display = TextStyle(fontFamily = FontFamily.Serif, fontWeight = FontWeight.SemiBold, fontSize = 30.sp, lineHeight = 36.sp)
    val hero = TextStyle(fontFamily = FontFamily.Serif, fontWeight = FontWeight.SemiBold, fontSize = 56.sp, lineHeight = 60.sp)
    val title = TextStyle(fontFamily = FontFamily.Serif, fontWeight = FontWeight.SemiBold, fontSize = 22.sp, lineHeight = 28.sp)
    val body = TextStyle(fontSize = 17.sp, lineHeight = 24.sp)
    val small = TextStyle(fontSize = 14.sp, lineHeight = 20.sp)
    val label = TextStyle(fontSize = 13.sp, lineHeight = 16.sp, fontWeight = FontWeight.Medium, letterSpacing = 1.2.sp)
    val mono = TextStyle(fontFamily = FontFamily.Monospace, fontSize = 16.sp, lineHeight = 24.sp)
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
        MaterialTheme(colorScheme = scheme, content = content)
    }
}
