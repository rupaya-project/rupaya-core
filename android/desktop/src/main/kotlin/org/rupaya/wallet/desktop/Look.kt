package org.rupaya.wallet.desktop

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
import androidx.compose.ui.text.platform.Font
import androidx.compose.ui.unit.sp

/**
 * The phone's three looks (android/app/.../ui/Theme.kt), same values, so a person sees one product.
 * shortcut: copied because the phone's Theme.kt loads fonts through Android resources; move both into :shared
 * with Compose resources when the shared module lands.
 */
@Immutable
data class Palette(
    val bg: Color, val panel: Color, val ink: Color, val mute: Color, val accent: Color, val onAccent: Color,
    val danger: Color, val good: Color, val rule: Color, val dark: Boolean, val logo: Color,
    /** The vault metal: the dial's ticks and the seal. */
    val metal: Color,
)

val Indigo = Palette(
    bg = Color(0xFF0F0B24), panel = Color(0xFF1A1440), ink = Color(0xFFEFECFB), mute = Color(0xFFA8A1CF),
    accent = Color(0xFFB9B0FF), onAccent = Color(0xFF140F33), danger = Color(0xFFEF7A72), good = Color(0xFF6FD39A),
    rule = Color(0xFF2F2766), dark = true, logo = Color.White, metal = Color(0xFFC9A24D),
)
val Brass = Palette(
    bg = Color(0xFF1F1611), panel = Color(0xFF2B1F17), ink = Color(0xFFF0E4CF), mute = Color(0xFFB7A78C),
    accent = Color(0xFFC9A24D), onAccent = Color(0xFF1F1611), danger = Color(0xFFC0544F), good = Color(0xFF6FAE86),
    rule = Color(0xFF4A3828), dark = true, logo = Color(0xFFC9A24D), metal = Color(0xFFE2C27A),
)
val Parchment = Palette(
    bg = Color(0xFFF5EEDF), panel = Color(0xFFFFFAF0), ink = Color(0xFF221A12), mute = Color(0xFF6B5D4A),
    accent = Color(0xFF8A6418), onAccent = Color(0xFFFFFAF0), danger = Color(0xFF9E2F2A), good = Color(0xFF2F6B47),
    rule = Color(0xFFD9CBB0), dark = false, logo = Color(0xFF231861), metal = Color(0xFF8A6418),
)

val LOOKS = listOf("indigo" to Indigo, "brass" to Brass, "parchment" to Parchment)
fun paletteFor(name: String) = LOOKS.firstOrNull { it.first == name }?.second ?: Indigo

val LocalPalette = staticCompositionLocalOf { Indigo }

private val Condensed = FontFamily(Font("barlow_sc_medium.ttf", FontWeight.Medium), Font("barlow_sc_semibold.ttf", FontWeight.SemiBold))
private val Sans = FontFamily(
    Font("barlow_regular.ttf", FontWeight.Normal), Font("barlow_medium.ttf", FontWeight.Medium), Font("barlow_semibold.ttf", FontWeight.SemiBold),
)
private val Mono = FontFamily(Font("jetbrains_mono.ttf", FontWeight.Normal))

object Type {
    val wordmark = TextStyle(fontFamily = Condensed, fontWeight = FontWeight.SemiBold, fontSize = 22.sp, letterSpacing = 4.sp)
    val display = TextStyle(fontFamily = Condensed, fontWeight = FontWeight.SemiBold, fontSize = 40.sp, lineHeight = 46.sp)
    /** The savings figure: tabular, so digits do not jump while blocks arrive. */
    val hero = TextStyle(fontFamily = Condensed, fontWeight = FontWeight.SemiBold, fontSize = 84.sp, lineHeight = 88.sp, fontFeatureSettings = "tnum, lnum")
    val title = TextStyle(fontFamily = Condensed, fontWeight = FontWeight.Medium, fontSize = 26.sp, lineHeight = 32.sp)
    val body = TextStyle(fontFamily = Sans, fontSize = 17.sp, lineHeight = 26.sp)
    val small = TextStyle(fontFamily = Sans, fontSize = 15.sp, lineHeight = 22.sp)
    val label = TextStyle(fontFamily = Sans, fontSize = 12.sp, lineHeight = 16.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 1.8.sp)
    val button = TextStyle(fontFamily = Sans, fontSize = 16.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 0.3.sp)
    val mono = TextStyle(fontFamily = Mono, fontSize = 14.sp, lineHeight = 22.sp)
    val monoBig = TextStyle(fontFamily = Mono, fontSize = 16.sp, lineHeight = 26.sp)
}

@Composable
fun DesktopTheme(name: String, content: @Composable () -> Unit) {
    val p = paletteFor(name)
    val scheme = if (p.dark) darkColorScheme(primary = p.accent, onPrimary = p.onAccent, background = p.bg, surface = p.panel,
        onBackground = p.ink, onSurface = p.ink, error = p.danger, outline = p.rule)
    else lightColorScheme(primary = p.accent, onPrimary = p.onAccent, background = p.bg, surface = p.panel,
        onBackground = p.ink, onSurface = p.ink, error = p.danger, outline = p.rule)
    CompositionLocalProvider(LocalPalette provides p) { MaterialTheme(colorScheme = scheme, content = content) }
}
