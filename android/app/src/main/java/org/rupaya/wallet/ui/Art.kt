package org.rupaya.wallet.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import kotlin.math.cos
import kotlin.math.sin

/** The eight-pointed star (khatam): two squares, one turned 45 degrees. The brand mark. */
fun DrawScope.khatam(center: Offset, r: Float, color: Color, width: Float, fill: Color? = null) {
    val star = Path()
    for (i in 0 until 16) {
        val a = Math.PI / 8 * i - Math.PI / 2
        val rr = if (i % 2 == 0) r else r * 0.7654f // the inner corners of two overlapping squares
        val p = Offset(center.x + (rr * cos(a)).toFloat(), center.y + (rr * sin(a)).toFloat())
        if (i == 0) star.moveTo(p.x, p.y) else star.lineTo(p.x, p.y)
    }
    star.close()
    if (fill != null) drawPath(star, fill)
    drawPath(star, color, style = Stroke(width, join = StrokeJoin.Miter))
    drawCircle(color, r * 0.34f, center, style = Stroke(width))
}

/** The Rupaya icon (the R-rupee pennant), traced from "Rupaya Logo Files/02 Icon"; box 255.9 x 232.12. */
private const val LOGO_W = 255.9f
private const val LOGO_H = 232.12f
private val logoPath: Path by lazy {
    androidx.compose.ui.graphics.vector.PathParser().parsePathString(
        "M136.26,155.1L161.4,199.89L138.47,224.15C133.68,229.21 126.95,232.12 119.99,232.12C110.42,232.12 101.75,226.84 97.37,218.35L11.14,51.48L118.95,51.48C129.35,51.48 137.82,59.94 137.82,70.35C137.82,80.76 129.35,89.22 118.95,89.22L99.28,89.22L112.81,113.33L93.59,113.33L102.9,129.33L121.8,129.33L127.28,139.1L108.34,139.1L117.65,155.1ZM248.18,108.09L175.79,184.66L159.2,155.1L176.36,155.1L167.06,139.1L150.22,139.1L144.73,129.33L161.61,129.33L152.31,113.33L135.75,113.33L132.15,106.91C147.1,101.5 157.82,87.15 157.82,70.35C157.82,48.92 140.38,31.48 118.95,31.48L1.6,31.48C0,24.99 1.02,18.11 4.6,12.22C9.26,4.57 17.38,0 26.32,0C26.54,0 26.77,0 27,0.01L137.75,0L138.09,0L138.43,0.01C142.81,0.2 147.09,1.52 150.81,3.84L151.2,4.09L151.58,4.35L243.62,69.32C249.86,73.4 253.97,79.95 254.92,87.36C255.9,94.97 253.44,102.52 248.18,108.09Z",
    ).toPath()
}

/** Draws the Rupaya icon filled with [color], fitted and centred in a square of side [side]. */
fun DrawScope.rupayaLogo(center: Offset, side: Float, color: Color) {
    val k = side / LOGO_W
    translate(center.x - LOGO_W * k / 2, center.y - LOGO_H * k / 2) {
        scale(k, k, pivot = Offset.Zero) { drawPath(logoPath, color) }
    }
}

/** The brand mark: the Rupaya icon. */
@Composable
fun Mark(size: Dp, color: Color, modifier: Modifier = Modifier) {
    Canvas(modifier.size(size)) { rupayaLogo(center, this.size.minDimension, color) }
}

/** A faint tiled field of stars and links behind the welcome screen. */
@Composable
fun Lattice(color: Color, modifier: Modifier = Modifier) {
    Canvas(modifier) {
        val step = 72.dp.toPx()
        val r = step * 0.30f
        var y = -step / 2
        var row = 0
        while (y < size.height + step) {
            var x = if (row % 2 == 0) 0f else step / 2
            while (x < size.width + step) {
                khatam(Offset(x, y), r, color, 1.dp.toPx())
                drawLine(color, Offset(x + r, y), Offset(x + step - r, y), 1.dp.toPx())
                x += step
            }
            y += step / 2
            row++
        }
    }
}

/** Arrow into (received) or out of (sent) a ring: drawn, not an emoji or a stock icon. */
@Composable
fun FlowIcon(incoming: Boolean, color: Color, modifier: Modifier = Modifier) {
    Canvas(modifier.size(40.dp)) {
        val w = 1.8.dp.toPx()
        val c = center
        val r = size.minDimension / 2 - w
        drawCircle(color.copy(alpha = 0.14f), r + w, c)
        drawCircle(color, r, c, style = Stroke(w))
        val s = r * 0.45f
        val (from, to) = if (incoming) Offset(c.x + s, c.y - s) to Offset(c.x - s, c.y + s)
        else Offset(c.x - s, c.y + s) to Offset(c.x + s, c.y - s)
        drawLine(color, from, to, w, StrokeCap.Round)
        val head = Path().apply {
            if (incoming) { moveTo(to.x, to.y - s); lineTo(to.x, to.y); lineTo(to.x + s, to.y) }
            else { moveTo(to.x - s, to.y); lineTo(to.x, to.y); lineTo(to.x, to.y + s) }
        }
        drawPath(head, color, style = Stroke(w, cap = StrokeCap.Round, join = StrokeJoin.Round))
    }
}

/** Two overlapping sheets: copy. */
@Composable
fun CopyIcon(color: Color, modifier: Modifier = Modifier) {
    Canvas(modifier.size(20.dp)) {
        val w = 1.6.dp.toPx()
        val u = size.minDimension
        drawRoundRect(color, Offset(u * 0.32f, u * 0.08f), androidx.compose.ui.geometry.Size(u * 0.6f, u * 0.66f),
            androidx.compose.ui.geometry.CornerRadius(2.dp.toPx()), style = Stroke(w))
        drawRoundRect(color, Offset(u * 0.08f, u * 0.28f), androidx.compose.ui.geometry.Size(u * 0.6f, u * 0.66f),
            androidx.compose.ui.geometry.CornerRadius(2.dp.toPx()), style = Stroke(w))
    }
}

/** A thin brass rule with a small star in the middle: the engraved divider. */
@Composable
fun Divider(color: Color, modifier: Modifier = Modifier) {
    Canvas(modifier) {
        val y = size.height / 2
        val r = 5.dp.toPx()
        drawLine(color, Offset(0f, y), Offset(size.width / 2 - r * 2, y), 1.dp.toPx())
        drawLine(color, Offset(size.width / 2 + r * 2, y), Offset(size.width, y), 1.dp.toPx())
        khatam(Offset(size.width / 2, y), r, color, 1.dp.toPx())
    }
}
