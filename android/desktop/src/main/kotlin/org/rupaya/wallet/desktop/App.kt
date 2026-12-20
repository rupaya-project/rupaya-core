package org.rupaya.wallet.desktop

import org.rupaya.wallet.SpendRequest

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.rupaya.wallet.Amount
import org.rupaya.wallet.Payment
import org.rupaya.wallet.QrMatrix
import org.rupaya.wallet.ui.khatam
import org.rupaya.wallet.ui.rupayaLogo
import kotlin.math.cos
import kotlin.math.sin

/** Below this window width the layout tightens: a narrower rail, a smaller figure and dial. */
val LocalCompact = androidx.compose.runtime.staticCompositionLocalOf { false }

@Composable
fun App(m: DesktopModel) {
    DesktopTheme(m.theme) {
        val p = LocalPalette.current
        androidx.compose.foundation.layout.BoxWithConstraints(Modifier.fillMaxSize()) {
          val compact = maxWidth < 1100.dp
          androidx.compose.runtime.CompositionLocalProvider(LocalCompact provides compact) {
          Row(Modifier.fillMaxSize().background(p.bg)) {
            if (m.page !is Page.Pair && m.page !is Page.Unlock) Rail(m)
            Box(Modifier.fillMaxSize().padding(horizontal = if (compact) 36.dp else 56.dp, vertical = if (compact) 32.dp else 44.dp), contentAlignment = Alignment.TopCenter) {
              Box(Modifier.fillMaxHeight().widthIn(max = 1200.dp).fillMaxWidth()) {
                m.notice?.let { Text(it, style = Type.small, color = p.mute, modifier = Modifier.align(Alignment.BottomCenter).clickable { m.notice = null }) }
                when (val pg = m.page) {
                    Page.Pair -> PairPage(m)
                    Page.Unlock -> UnlockPage(m)
                    Page.Vault -> VaultPage(m)
                    Page.Receive -> ReceivePage(m)
                    Page.Spend -> SpendPage(m)
                    is Page.Request -> RequestPage(m, pg)
                    Page.Node -> NodePage(m)
                    is Page.Explorer -> ExplorerPage(m, pg)
                }
              }
            }
          }
          }
        }
    }
}

// ---------------------------------------------------------------- frame

@Composable
private fun Rail(m: DesktopModel) {
    val p = LocalPalette.current
    Column(Modifier.width(if (LocalCompact.current) 212.dp else 248.dp).fillMaxHeight().background(p.panel).padding(if (LocalCompact.current) 22.dp else 28.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Canvas(Modifier.size(30.dp)) { rupayaLogo(center, size.minDimension, p.logo) }
            Spacer(Modifier.width(12.dp))
            Text("RUPAYA", style = Type.wordmark, color = p.ink)
        }
        Text("STRONG BOX", style = Type.label, color = p.metal, modifier = Modifier.padding(start = 42.dp, top = 2.dp))
        Spacer(Modifier.height(40.dp))
        NavItem("Savings", m.page == Page.Vault) { m.go(Page.Vault) }
        NavItem("Receive", m.page == Page.Receive) { m.go(Page.Receive) }
        NavItem("Spend", m.page == Page.Spend || m.page is Page.Request) { m.go(Page.Spend) }
        NavItem("Explorer", m.page is Page.Explorer) { m.explore(null) }
        NavItem("Node and mining", m.page == Page.Node) { m.go(Page.Node) }
        Spacer(Modifier.weight(1f))
        Box(Modifier.fillMaxWidth().height(1.dp).background(p.rule))
        Spacer(Modifier.height(18.dp))
        TrustBadge(m)
        Spacer(Modifier.height(20.dp))
        Text("LOOK", style = Type.label, color = p.mute, modifier = Modifier.padding(bottom = 8.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            LOOKS.forEach { (name, pal) ->
                Box(Modifier.size(18.dp).clip(RoundedCornerShape(9.dp)).background(pal.bg)
                    .border(2.dp, if (m.theme == name) p.accent else p.rule, RoundedCornerShape(9.dp))
                    .clickable { m.theme = name })
            }
        }
        Text("Lock window", style = Type.small, color = p.ink, maxLines = 1, softWrap = false,
            modifier = Modifier.padding(top = 16.dp).clip(RoundedCornerShape(8.dp)).border(1.dp, p.rule, RoundedCornerShape(8.dp))
                .clickable { m.lock() }.padding(horizontal = 14.dp, vertical = 8.dp))
    }
}

@Composable
private fun NavItem(text: String, on: Boolean, click: () -> Unit) {
    val p = LocalPalette.current
    Row(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).background(if (on) p.bg else Color.Transparent)
            .clickable(onClick = click).padding(horizontal = 14.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(width = 3.dp, height = 18.dp).background(if (on) p.accent else Color.Transparent))
        Spacer(Modifier.width(12.dp))
        Text(text, style = Type.body, color = if (on) p.ink else p.mute)
    }
}

private fun trustWords(t: Trust, m: DesktopModel) = when (t) {
    Trust.STARTING -> "Starting the node"
    Trust.CONNECTING -> "Looking for peers"
    Trust.CATCHING_UP -> "Checking blocks ${fmtInt(m.info?.height ?: 0)} of ${fmtInt(m.info?.headers ?: 0)}"
    Trust.VERIFIED -> "Checked by this computer"
}

@Composable
private fun TrustBadge(m: DesktopModel) {
    val p = LocalPalette.current
    val t = m.trust
    Column {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(9.dp).clip(RoundedCornerShape(5.dp)).background(if (t == Trust.VERIFIED) p.good else p.metal))
            Spacer(Modifier.width(10.dp))
            Text(trustWords(t, m), style = Type.small, color = p.ink, maxLines = 2)
        }
        Text(
            "Full node · block ${fmtInt(m.info?.height ?: 0)}",
            style = Type.small, color = p.mute, maxLines = 1, modifier = Modifier.padding(start = 19.dp, top = 2.dp),
        )
    }
}

// ---------------------------------------------------------------- the dial (signature art)

/**
 * The strong box's dial: 72 ticks of vault metal, an arc that fills as this computer checks blocks
 * against their headers, and the brand star at the centre. When everything is checked, the dial turns
 * a quarter, once, like a lock closing.
 */
@Composable
fun Dial(m: DesktopModel, size: Dp, paired: Boolean = true) {
    val p = LocalPalette.current
    val info = m.info
    val done = if (info == null || info.headers == 0) 0f else (info.height.toFloat() / info.headers).coerceIn(0f, 1f)
    val turn = remember { Animatable(0f) }
    val verified = paired && m.trust == Trust.VERIFIED
    LaunchedEffect(verified) { if (verified) turn.animateTo(90f, tween(1400, easing = FastOutSlowInEasing)) else turn.snapTo(0f) }
    Canvas(Modifier.size(size)) {
        val c = center
        val r = this.size.minDimension / 2
        drawCircle(p.panel, r * 0.98f, c)
        rotate(turn.value, c) {
            for (i in 0 until 72) {
                val a = Math.toRadians(i * 5.0 - 90)
                val long = i % 6 == 0
                val r0 = r * (if (long) 0.80f else 0.85f)
                drawLine(
                    if (long) p.metal else p.metal.copy(alpha = 0.5f),
                    Offset(c.x + r0 * cos(a).toFloat(), c.y + r0 * sin(a).toFloat()),
                    Offset(c.x + r * 0.92f * cos(a).toFloat(), c.y + r * 0.92f * sin(a).toFloat()),
                    strokeWidth = if (long) 3f else 1.5f, cap = StrokeCap.Round,
                )
            }
            khatam(c, r * 0.56f, p.metal.copy(alpha = 0.45f), 2f)
        }
        val ring = r * 0.70f
        drawCircle(p.rule, ring, c, style = Stroke(10f))
        drawArc(
            if (verified) p.good else p.accent, -90f, 360f * done, false,
            topLeft = Offset(c.x - ring, c.y - ring), size = Size(ring * 2, ring * 2), style = Stroke(10f, cap = StrokeCap.Round),
        )
        drawCircle(p.bg, r * 0.30f, c)
        drawCircle(p.metal.copy(alpha = 0.35f), r * 0.30f, c, style = Stroke(1.5f))
        rupayaLogo(Offset(c.x + r * 0.01f, c.y + r * 0.01f), r * 0.36f, p.logo)
    }
}

// ---------------------------------------------------------------- pages

@Composable
private fun PairPage(m: DesktopModel) {
    val p = LocalPalette.current
    var code by remember { mutableStateOf("") }
    var pass by remember { mutableStateOf("") }
    Row(Modifier.fillMaxSize(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
            Dial(m, if (LocalCompact.current) 280.dp else 360.dp, paired = false)
            Spacer(Modifier.height(20.dp))
            Text("Not paired yet", style = Type.small, color = p.mute)
        }
        Spacer(Modifier.width(if (LocalCompact.current) 36.dp else 56.dp))
        val scroll = rememberScrollState()
        Box(Modifier.weight(1.1f).widthIn(max = 580.dp)) { // the bar says there is more below on a short window
        androidx.compose.foundation.VerticalScrollbar(androidx.compose.foundation.rememberScrollbarAdapter(scroll), Modifier.align(Alignment.CenterEnd).fillMaxHeight(),
            style = androidx.compose.foundation.ScrollbarStyle(16.dp, 6.dp, RoundedCornerShape(3.dp), 300, p.mute.copy(alpha = 0.55f), p.mute))
        Column(Modifier.padding(end = 20.dp).verticalScroll(scroll).padding(vertical = 24.dp)) {
            Text("STRONG BOX", style = Type.label, color = p.metal)
            Spacer(Modifier.height(10.dp))
            Text("Keep your savings where you can see them, and the keys on your phone.", style = display(), color = p.ink)
            Spacer(Modifier.height(18.dp))
            Text(
                "This computer checks every block itself and watches your savings. It never holds your 24 words, " +
                    "so it can never spend. Your phone does that.",
                style = Type.body, color = p.mute,
            )
            var settled by remember { mutableStateOf(false) }
            LaunchedEffect(Unit) { kotlinx.coroutines.delay(15_000); settled = true } // peers is 0 for the first polls of any start
            if (settled && nothingToJoin(m.info)) {
                Spacer(Modifier.height(20.dp))
                Card {
                    Text("Nothing to join yet", style = Type.title.copy(fontSize = 21.sp, lineHeight = 26.sp), color = p.ink)
                    Spacer(Modifier.height(6.dp))
                    Text(
                        if (m.network == org.rupaya.wallet.Network.REGTEST)
                            "The practice chain runs only when the demo runs on this computer (android/desktop-demo.sh, for developers). " +
                                "It is not running, so there is no one to talk to."
                        else "The ${netName(m.network)} is not open yet, so this computer has no one to talk to. " +
                            "When one opens, this computer joins it by itself. This is a developer preview.",
                        style = Type.small, color = p.mute,
                    )
                }
            }
            Spacer(Modifier.height(28.dp))
            Step(1, "On your phone: Settings, then Pair a computer, then Copy code. Get it to this computer, for example in a message to yourself.")
            Step(2, "Paste it here. It holds only public keys: whoever reads it can see your savings, never spend them.")
            Spacer(Modifier.height(16.dp))
            Field(code, { code = it }, "Pairing code (rupxwatch1:…)", mono = true, lines = 3)
            Spacer(Modifier.height(12.dp))
            Field(pass, { pass = it }, "A passphrase for this computer (8+ characters)", secret = true)
            Text("It locks this window and the keys file on this computer. It cannot unlock any money.", style = Type.small, color = p.mute, modifier = Modifier.padding(top = 6.dp))
            Spacer(Modifier.height(20.dp))
            Primary("Pair", enabled = !m.busy && code.isNotBlank() && pass.length >= 8) { m.pair(code, pass) }
            if (!m.busy && (code.isBlank() || pass.length < 8))
                Text(if (code.isBlank()) "Paste the code from your phone to pair." else "The passphrase needs 8 characters or more.",
                    style = Type.small, color = p.mute, modifier = Modifier.padding(top = 6.dp))
            ErrorLine(m.error)
            Spacer(Modifier.height(14.dp))
            NetworkLine(m)
        }
        }
    }
}

@Composable
private fun UnlockPage(m: DesktopModel) {
    val p = LocalPalette.current
    var pass by remember { mutableStateOf("") }
    Column(Modifier.fillMaxSize(), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
        Dial(m, 280.dp, paired = false)
        Spacer(Modifier.height(28.dp))
        Text("Open the strong box", style = display(), color = p.ink)
        Spacer(Modifier.height(8.dp))
        Text("It watches your savings and checks every block. It never spends.", style = Type.body, color = p.mute)
        Spacer(Modifier.height(18.dp))
        Box(Modifier.width(420.dp)) { Field(pass, { pass = it }, "Passphrase", secret = true, onEnter = { m.unlock(pass) }) }
        Spacer(Modifier.height(16.dp))
        Primary("Open", enabled = !m.busy && pass.isNotEmpty()) { m.unlock(pass) }
        ErrorLine(m.error)
        Spacer(Modifier.height(18.dp))
        NetworkLine(m)
    }
}

@Composable
private fun VaultPage(m: DesktopModel) {
    val p = LocalPalette.current
    val s = m.savings
    Row(Modifier.fillMaxSize()) {
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState())) {
            Text("SAVINGS · POST-QUANTUM", style = Type.label, color = p.metal)
            Spacer(Modifier.height(8.dp))
            Row {
                Text(
                    if (s == null) "—" else Amount.format(s.total), maxLines = 1, softWrap = false, color = p.ink, modifier = Modifier.alignByBaseline(),
                    style = if (LocalCompact.current) Type.hero.copy(fontSize = 60.sp, lineHeight = 64.sp) else Type.hero,
                )
                Spacer(Modifier.width(14.dp))
                Text("RUPX", style = Type.title, color = p.mute, maxLines = 1, modifier = Modifier.alignByBaseline())
            }
            Text(
                when (m.trust) {
                    Trust.VERIFIED -> "Checked by this computer, every block from 0 to ${fmtInt(m.info!!.height)}."
                    else -> "${trustWords(m.trust, m)}. The figure may change until this computer has checked every block."
                },
                style = Type.body, color = if (m.trust == Trust.VERIFIED) p.good else p.mute,
            )
            if (s != null && s.pending > 0) Text("${Amount.format(s.pending)} RUPX is on its way out.", style = Type.small, color = p.mute)
            Spacer(Modifier.height(30.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                Primary("Receive into savings") { m.go(Page.Receive) }
                Secondary("Spend from savings") { m.go(Page.Spend) }
            }
            Spacer(Modifier.height(40.dp))
            Text("PAYMENTS", style = Type.label, color = p.mute)
            Spacer(Modifier.height(8.dp))
            if (m.history.isEmpty()) Text("Nothing yet. Payments into your savings appear here as soon as a block holds them.", style = Type.body, color = p.mute)
            m.history.take(12).forEach { PaymentRow(it) }
        }
        val compact = LocalCompact.current
        Spacer(Modifier.width(if (compact) 28.dp else 48.dp))
        Column(Modifier.width(if (compact) 250.dp else 320.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            Dial(m, if (compact) 220.dp else 300.dp)
            Spacer(Modifier.height(28.dp))
            Card {
                Text("Only your phone can spend", style = Type.title.copy(fontSize = 21.sp, lineHeight = 26.sp), color = p.ink)
                Spacer(Modifier.height(8.dp))
                Text(
                    "This computer holds public keys, not your 24 words, so it cannot sign a payment. If it is stolen, a thief learns what you hold, not how to spend it.",
                    style = Type.small, color = p.mute,
                )
            }
        }
    }
}

@Composable
private fun PaymentRow(pay: Payment) {
    val p = LocalPalette.current
    Row(Modifier.fillMaxWidth().padding(vertical = 12.dp), verticalAlignment = Alignment.CenterVertically) {
        Canvas(Modifier.size(28.dp)) {
            drawCircle(if (pay.incoming) p.good.copy(alpha = 0.18f) else p.accent.copy(alpha = 0.18f))
            val y = if (pay.incoming) 1f else -1f
            val path = Path().apply {
                moveTo(center.x, center.y - 7f * y); lineTo(center.x, center.y + 7f * y)
                moveTo(center.x - 6f, center.y + 1f * y); lineTo(center.x, center.y + 7f * y); lineTo(center.x + 6f, center.y + 1f * y)
            }
            drawPath(path, if (pay.incoming) p.good else p.accent, style = Stroke(2.5f, cap = StrokeCap.Round))
        }
        Spacer(Modifier.width(16.dp))
        Column(Modifier.weight(1f)) {
            Text(if (pay.incoming) "Into savings" else "Out of savings", style = Type.body, color = p.ink)
            Text(
                when (pay.state) {
                    "CONFIRMED" -> "In block ${fmtInt(pay.height ?: 0)} · " + if (pay.confirmations == 1) "1 confirmation" else "${fmtInt(pay.confirmations)} confirmations"
                    "FAILED" -> "Failed: the coins came back"
                    else -> "Waiting for a block"
                },
                style = Type.small, color = p.mute,
            )
        }
        Text((if (pay.incoming) "+" else "−") + Amount.format(pay.amount) + " RUPX", style = Type.monoBig, color = if (pay.incoming) p.good else p.ink)
    }
    Box(Modifier.fillMaxWidth().height(1.dp).background(p.rule))
}

@Composable
private fun ReceivePage(m: DesktopModel) {
    val p = LocalPalette.current
    val addr = m.receive
    val clip = LocalClipboardManager.current
    Row(Modifier.fillMaxSize(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text("RECEIVE INTO SAVINGS", style = Type.label, color = p.metal)
            Spacer(Modifier.height(10.dp))
            Text("Give this address to whoever is paying you.", style = display(), color = p.ink)
            Spacer(Modifier.height(16.dp))
            Text(
                "It is one of the savings keys your phone shared. The money lands in post-quantum savings, and only your phone can move it.",
                style = Type.body, color = p.mute,
            )
            Spacer(Modifier.height(24.dp))
            if (addr != null) {
                Card { SelectionContainer { Text(addr, style = Type.monoBig, color = p.ink) } }
                Spacer(Modifier.height(16.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                    Primary("Copy address") { clip.setText(AnnotatedString(addr)) }
                    Secondary("New address", enabled = !m.busy) { m.newAddress() }
                }
            }
            ErrorLine(m.error?.let { if (it == "RANGE") "No new savings address right now: 20 that you gave out are still unpaid, or this pairing's keys are used up. Give out one you already have." else it })
        }
        Spacer(Modifier.width(if (LocalCompact.current) 36.dp else 56.dp))
        if (addr != null) Qr(m.qr(addr.uppercase()), if (LocalCompact.current) 280.dp else 360.dp)
    }
}

@Composable
private fun SpendPage(m: DesktopModel) {
    val p = LocalPalette.current
    var to by remember { mutableStateOf("") }
    var amount by remember { mutableStateOf("") }
    Column(Modifier.widthIn(max = 560.dp)) {
        Text("SPEND FROM SAVINGS", style = Type.label, color = p.metal)
        Spacer(Modifier.height(10.dp))
        Text("Prepare a payment. Approve it on your phone.", style = display(), color = p.ink)
        Spacer(Modifier.height(16.dp))
        Text(
            "Available: ${m.savings?.let { Amount.format(it.spendable) } ?: "—"} RUPX. The phone adds the fee and shows you the total before it signs.",
            style = Type.body, color = p.mute,
        )
        Spacer(Modifier.height(24.dp))
        Field(to, { to = it.trim() }, "Pay to (address)", mono = true)
        val clip = androidx.compose.ui.platform.LocalClipboardManager.current
        val hrp = when (m.network) { org.rupaya.wallet.Network.MAINNET -> "rupx1"; org.rupaya.wallet.Network.TESTNET -> "trupx1"; else -> "rrupx1" }
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("Paste", style = Type.small, color = p.accent,
                modifier = Modifier.clickable { clip.getText()?.text?.trim()?.let { to = it } }.padding(vertical = 6.dp).padding(end = 14.dp))
            if (to.isNotEmpty() && !requestAddressOk(to, m.network))
                Text("Not an address for this network yet. It starts with $hrp", style = Type.small, color = p.mute)
        }
        Spacer(Modifier.height(8.dp))
        Field(amount, { amount = it }, "Amount in RUPX")
        m.savings?.let { sv ->
            if (sv.spendable > 0) Text("Send everything. The phone takes the fee from it.", style = Type.small, color = p.accent,
                modifier = Modifier.padding(top = 6.dp).clickable { amount = Amount.format(sv.spendable) }.padding(vertical = 4.dp))
        }
        Spacer(Modifier.height(20.dp))
        Primary("Show the request for my phone") { m.request(to, amount) }
        ErrorLine(m.error?.let {
            when (it) {
                "BAD_ADDRESS" -> "That does not look like a Rupaya address for this network (${netName(m.network)})."
                "SILENT_PAYMENT" -> "Savings cannot pay a private (silent-payment) address. Ask for a key or savings address instead."
                "AMOUNT_RANGE" -> "Type an amount, like 12.5."
                "INSUFFICIENT_FUNDS" -> "That is more than your savings hold."
                else -> it
            }
        })
    }
}

@Composable
private fun RequestPage(m: DesktopModel, r: Page.Request) {
    val p = LocalPalette.current
    val text = SpendRequest.encode(r.address, r.paisa)
    val done = m.paidTx?.let { t -> approvedFor(r, m.history.filter { it.txid == t }) } // its outputs, read here, pay this address
    if (done != null) { ApprovedPage(m, r, done); return }
    Row(Modifier.fillMaxSize(), verticalAlignment = Alignment.CenterVertically) {
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            Qr(m.qr(text), if (LocalCompact.current) 180.dp else 220.dp)
            Spacer(Modifier.height(10.dp))
            Text("The same request as a QR code.\nThe Rupaya app cannot scan yet.", style = Type.small, color = p.mute,
                textAlign = androidx.compose.ui.text.style.TextAlign.Center)
        }
        Spacer(Modifier.width(if (LocalCompact.current) 36.dp else 56.dp))
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState())) {
            Text("THIS COMPUTER CANNOT SPEND", style = Type.label, color = p.metal)
            Spacer(Modifier.height(10.dp))
            Text("Approve on your phone.", style = display(), color = p.ink)
            Spacer(Modifier.height(24.dp))
            Card {
                Text("${Amount.format(r.paisa)} RUPX", style = Type.title, color = p.ink)
                Spacer(Modifier.height(4.dp))
                Spacer(Modifier.height(8.dp))
                Text("TO · CHECK IT MATCHES YOUR PHONE", style = Type.label, color = p.metal)
                Spacer(Modifier.height(6.dp))
                Text(addressLines(r.address), style = Type.monoBig, color = p.ink)
                Spacer(Modifier.height(6.dp))
                Text("from savings · the phone adds the fee", style = Type.small, color = p.mute)
            }
            Spacer(Modifier.height(20.dp))
            Step(1, "Copy the request and get it to your phone, for example in a message to yourself. Paste it into Send there.")
            Step(2, "Check the amount and address there. If they differ from this screen, believe the phone.")
            Step(3, "Approve. It shows here once a block holds it.")
            Spacer(Modifier.height(20.dp))
            var showText by remember { mutableStateOf(false) }
            val clip = androidx.compose.ui.platform.LocalClipboardManager.current
            Row(horizontalArrangement = Arrangement.spacedBy(14.dp), verticalAlignment = Alignment.CenterVertically) {
                Primary(if (showText) "Copied" else "Copy request") { clip.setText(androidx.compose.ui.text.AnnotatedString(text)); showText = true }
                Secondary("Stop watching") { m.go(Page.Vault) }
            }
            if (showText) {
                Spacer(Modifier.height(12.dp))
                SelectionContainer { Text(text, style = Type.mono, color = p.mute) }
            }
            Spacer(Modifier.height(20.dp))
            WaitingLine(m, r)
            Spacer(Modifier.height(32.dp))
        }
    }
}

/** What the request page is doing while the phone has not paid yet, so "not yet" never looks like "never". */
@Composable
private fun WaitingLine(m: DesktopModel, r: Page.Request) {
    val p = LocalPalette.current
    val since = remember(r) { System.currentTimeMillis() }
    var now by remember { mutableStateOf(since) }
    LaunchedEffect(r) { while (true) { kotlinx.coroutines.delay(15_000); now = System.currentTimeMillis() } }
    val min = ((now - since) / 60_000).toInt()
    Row(verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(8.dp).clip(RoundedCornerShape(4.dp)).background(p.metal))
        Spacer(Modifier.width(10.dp))
        Text(
            "Waiting for your phone. This page checks each new block (now ${fmtInt(m.info?.height ?: 0)})" +
                (if (min > 0) " · shown $min min ago." else ".") + " Stay on it to see the approval.",
            style = Type.body, color = p.ink,
        )
    }
    if (m.sawOtherPayment) Text("A payment left savings that does not match this request. If you meant this one, check the amount and address on the phone.",
        style = Type.small, color = p.danger, modifier = Modifier.padding(top = 6.dp))
    else if (min >= 10) Text("Nothing yet. Is the phone on the same network (${netName(m.network)}) and connected?",
        style = Type.small, color = p.mute, modifier = Modifier.padding(top = 6.dp))
}

/** The loop closes on this computer: it sees, in a block it checked itself, the payment the phone signed. */
@Composable
private fun ApprovedPage(m: DesktopModel, r: Page.Request, paid: org.rupaya.wallet.Payment) {
    val p = LocalPalette.current
    Row(Modifier.fillMaxSize(), verticalAlignment = Alignment.CenterVertically) {
        Dial(m, if (LocalCompact.current) 280.dp else 340.dp)
        Spacer(Modifier.width(if (LocalCompact.current) 36.dp else 56.dp))
        Column(Modifier.weight(1f)) {
            val block = fmtInt(paid.height ?: 0)
            // "checked" only once this computer has checked every block it knows of, the same rule as the sidebar.
            val checked = m.trust == Trust.VERIFIED && (m.info?.height ?: 0) >= (paid.height ?: Int.MAX_VALUE)
            Text(if (checked) "APPROVED ON YOUR PHONE" else "SIGNED ON YOUR PHONE", style = Type.label, color = if (checked) p.good else p.metal)
            Spacer(Modifier.height(10.dp))
            Text(if (checked) "Sent in block\u00A0$block." else "Waiting to check block\u00A0$block.", style = display(), color = p.ink)
            Spacer(Modifier.height(16.dp))
            Text(
                "${Amount.format(r.paisa)} RUPX to ${r.address.take(10)}…${r.address.takeLast(6)}, " +
                    "${Amount.format(paid.amount - r.paisa)} RUPX fee. Your phone signed it; " +
                    (if (checked) "this computer checked the block." else "this computer is still checking the chain up to that block."),
                style = Type.body, color = p.mute,
            )
            if (checked) m.savings?.let {
                Spacer(Modifier.height(10.dp))
                Text("Savings now ${Amount.format(it.total)} RUPX", style = Type.title, color = p.ink)
            }
            Spacer(Modifier.height(28.dp))
            Primary("Back to savings") { m.go(Page.Vault) }
        }
    }
}

@Composable
private fun NodePage(m: DesktopModel) {
    val p = LocalPalette.current
    val i = m.info
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
        Text("NODE AND MINING", style = Type.label, color = p.metal)
        Spacer(Modifier.height(10.dp))
        Text("A full node. It checks every block's rules itself.", style = display(), color = p.ink)
        Spacer(Modifier.height(28.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(16.dp)) {
            Stat("Blocks checked", fmtInt(i?.height ?: 0))
            Stat("Headers known", fmtInt(i?.headers ?: 0))
            Stat("Peers", (i?.peers ?: 0).toString())
            Stat("Network", netName(m.network).replaceFirstChar { it.uppercase() })
        }
        Spacer(Modifier.height(24.dp))
        if (m.peers.isNotEmpty()) {
            Spacer(Modifier.height(20.dp))
            Box(Modifier.widthIn(max = 808.dp)) { Card {
                Text("PEERS", style = Type.label, color = p.metal)
                Spacer(Modifier.height(6.dp))
                m.peers.take(8).forEach { peer ->
                    Row(Modifier.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(peer.addr, style = Type.mono, color = p.ink, modifier = Modifier.width(260.dp))
                        Text(if (peer.ready) "connected" else "connecting", style = Type.small, color = p.mute)
                    }
                }
                if (m.peers.size > 8) Text("and ${m.peers.size - 8} more", style = Type.small, color = p.mute)
                Text("Peers only pass blocks along. Each block is checked here before it counts.", style = Type.small, color = p.mute, modifier = Modifier.padding(top = 8.dp))
            } }
        }
        Spacer(Modifier.height(20.dp))
        MineCard(m)
        Spacer(Modifier.height(20.dp))
        Box(Modifier.widthIn(max = 808.dp)) { Card {
            Text("NETWORK", style = Type.label, color = p.metal)
            Spacer(Modifier.height(6.dp))
            NetworkPicker(m)
            if ((i?.peers ?: 0) == 0 && m.network != org.rupaya.wallet.Network.REGTEST) Text(
                "No peers yet. The ${netName(m.network)} has no seed node until it opens; enter the address of a node you know.",
                style = Type.small, color = p.ink, modifier = Modifier.padding(top = 10.dp).widthIn(max = 620.dp),
            )
            Spacer(Modifier.height(12.dp))
            var peerText by remember { mutableStateOf(m.peer) }
            Row(Modifier.widthIn(max = 620.dp), verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.weight(1f)) { Field(peerText, { peerText = it }, "Peer (host:port), optional", mono = true) }
                Spacer(Modifier.width(12.dp))
                Secondary("Use peer", enabled = peerText.trim() != m.peer && Regex("^[A-Za-z0-9.\\-]+:[0-9]{1,5}$").matches(peerText.trim())) { m.usePeer(peerText) }
            }
        } }
        Spacer(Modifier.height(28.dp))
        val h = i?.height ?: 0
        val hd = (i?.headers ?: 0).coerceAtLeast(h)
        Text("${fmtInt(h)} of ${fmtInt(hd)} blocks checked", style = Type.small, color = p.ink)
        Spacer(Modifier.height(8.dp))
        Box(Modifier.widthIn(max = 808.dp).fillMaxWidth().height(4.dp).clip(RoundedCornerShape(2.dp)).background(p.rule)) {
            Box(Modifier.fillMaxWidth(if (hd == 0) 0f else h.toFloat() / hd).fillMaxHeight().background(if (m.trust == Trust.VERIFIED) p.good else p.accent))
        }
        Spacer(Modifier.height(24.dp))
        Text(
            "Every block's proof of work, every signature and every coin is checked here, from block 0, by the same code " +
                "that runs on every Rupaya node. Nothing on this page comes from a server.",
            style = Type.body, color = p.mute, modifier = Modifier.widthIn(max = 760.dp),
        )
    }
}

/**
 * The block explorer: every block read from this computer's own copy of the chain, decoded here.
 * No server is asked, so looking something up tells no one what you looked at.
 */
@Composable
private fun ExplorerPage(m: DesktopModel, pg: Page.Explorer) {
    val p = LocalPalette.current
    var q by remember(pg) { mutableStateOf(pg.query ?: "") }
    val rows = m.explored.takeIf { it.first == pg.query }?.second ?: emptyList()
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
        Text("EXPLORER", style = Type.label, color = p.metal)
        Spacer(Modifier.height(10.dp))
        Text("Every block, read from this computer's own copy.", style = display(), color = p.ink)
        Spacer(Modifier.height(8.dp))
        Text("No website is asked, so no one learns what you looked up." +
            (if (m.network != org.rupaya.wallet.Network.MAINNET) " This is the ${netName(m.network)}: its coins are test coins." else ""),
            style = Type.body, color = p.mute)
        Spacer(Modifier.height(22.dp))
        Row(Modifier.widthIn(max = 808.dp), verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.weight(1f)) { Field(q, { q = it }, "Block height, block hash or transaction id", mono = true, onEnter = { m.explore(q) }) }
            Spacer(Modifier.width(14.dp))
            Primary("Find", enabled = !m.busy) { m.explore(q) }
            if (pg.query != null) {
                Spacer(Modifier.width(10.dp))
                Secondary("Newest") { m.explore(null) }
            }
        }
        ErrorLine(m.error?.let { if (it == "MISSING_INPUT" || it == "RANGE") "Not found on this computer's chain. Transactions are found in the last 10,000 blocks." else it })
        Spacer(Modifier.height(22.dp))
        if (pg.query == null) {
            Text("NEWEST BLOCKS", style = Type.label, color = p.mute)
            Spacer(Modifier.height(6.dp))
            rows.forEach { b ->
                Row(
                    Modifier.widthIn(max = 808.dp).fillMaxWidth().clip(RoundedCornerShape(8.dp)).clickable { m.explore(b.getInt("height").toString()) }
                        .padding(vertical = 12.dp, horizontal = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text("#${fmtInt(b.getInt("height"))}", style = Type.title.copy(fontSize = 20.sp), color = p.ink, modifier = Modifier.width(120.dp))
                    Text(whenText(b.getLong("time")), style = Type.small, color = p.mute, modifier = Modifier.width(170.dp))
                    Text("${b.getInt("txs")} ${if (b.getInt("txs") == 1) "transaction" else "transactions"}", style = Type.small, color = p.ink, modifier = Modifier.width(150.dp))
                    Text(short(b.getString("hash")), style = Type.mono, color = p.mute, modifier = Modifier.weight(1f))
                    Text("›", style = Type.title, color = p.mute)
                }
                Box(Modifier.widthIn(max = 808.dp).fillMaxWidth().height(1.dp).background(p.rule))
            }
            rows.lastOrNull()?.getInt("height")?.takeIf { it > 0 }?.let { last ->
                Spacer(Modifier.height(14.dp))
                Secondary("Older: #${fmtInt(last - 1)} →") { m.explore((last - 1).toString()) }
            }
        } else rows.firstOrNull()?.let { head ->
            if (head.optBoolean("mempool")) {
                Text("Waiting for a block. Your node holds it in its memory pool.", style = Type.body, color = p.ink)
                Spacer(Modifier.height(14.dp))
            } else {
                val h = head.getInt("height")
                Box(Modifier.widthIn(max = 808.dp)) { Card {
                    Text("Block #${fmtInt(h)}", style = Type.title, color = p.ink)
                    Spacer(Modifier.height(6.dp))
                    Text("${whenText(head.getLong("time"))} · ${head.getInt("txs")} transactions · ${fmtInt(head.getInt("size"))} bytes · checked by this computer",
                        style = Type.small, color = p.mute)
                    Spacer(Modifier.height(8.dp))
                    SelectionContainer { Text(head.getString("hash"), style = Type.mono, color = p.mute) }
                    Spacer(Modifier.height(12.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        if (h > 0) Secondary("← #${fmtInt(h - 1)}") { m.explore((h - 1).toString()) }
                        if (h < (m.info?.height ?: 0)) Secondary("#${fmtInt(h + 1)} →") { m.explore((h + 1).toString()) }
                        Secondary("Newest") { m.explore(null) }
                    }
                } }
                Spacer(Modifier.height(18.dp))
            }
            val match = head.optString("match", "")
            if (match.isNotEmpty()) {
                Text("Transaction ${short(match, 8)} is in this block, outlined below.", style = Type.body, color = p.ink)
                Spacer(Modifier.height(12.dp))
            }
            val txs = rows.drop(1)
            val mine = m.history.map { it.txid }.toSet()
            txs.take(200).forEach { tx -> TxCard(tx, tx.getString("txid") == match, tx.getString("txid") in mine) }
            if (txs.size > 200) Text("and ${txs.size - 200} more", style = Type.small, color = p.mute)
        }
        Spacer(Modifier.height(32.dp))
    }
}

@Composable
private fun TxCard(tx: org.json.JSONObject, highlight: Boolean, yours: Boolean = false) {
    val p = LocalPalette.current
    Column(
        Modifier.widthIn(max = 808.dp).fillMaxWidth().padding(bottom = 12.dp).clip(RoundedCornerShape(12.dp)).background(p.panel)
            .border(if (highlight) 2.dp else 1.dp, if (highlight) p.accent else p.rule, RoundedCornerShape(12.dp)).padding(18.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text((if (yours) "YOURS · " else "") + (if (tx.getBoolean("coinbase")) "NEW COINS · BLOCK REWARD" else "PAYMENT · ${tx.getInt("inputs")} ${if (tx.getInt("inputs") == 1) "input" else "inputs"}"),
                style = Type.label, color = if (highlight) p.accent else p.metal)
            Spacer(Modifier.weight(1f))
            Text("${fmtInt(tx.getInt("size"))} bytes", style = Type.small, color = p.mute)
        }
        Spacer(Modifier.height(6.dp))
        SelectionContainer { Text(tx.getString("txid"), style = Type.mono, color = p.mute) }
        Spacer(Modifier.height(8.dp))
        val outs = tx.getJSONArray("outputs")
        for (i in 0 until outs.length()) {
            val o = outs.getJSONObject(i)
            val kind = when (o.getString("type")) { "savings" -> "a savings address (post-quantum)"; "key" -> "a key"; "script" -> "arrangement"; "data" -> "note"; else -> o.getString("type") }
            if (o.getString("type") == "data") continue // the coinbase's commitment, no money
            Row(Modifier.padding(vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("${org.rupaya.wallet.Amount.format(org.rupaya.wallet.Amount.parse(o.getString("amount")) ?: 0)} RUPX",
                    style = Type.monoBig, color = p.ink, modifier = Modifier.width(220.dp))
                Text("→ ", style = Type.small, color = p.mute)
                SelectionContainer { Text(short(o.getString("to"), 14), style = Type.mono, color = p.ink) }
                Spacer(Modifier.width(10.dp))
                Text(kind, style = Type.small, color = p.mute)
            }
        }
    }
}

/** An address in groups of 4 on 3 even lines; a short tail joins the group before it, so no line ends in a lone character. */
fun addressLines(a: String): String {
    val g = a.chunked(4).toMutableList()
    if (g.size > 1 && g.last().length < 4) g[g.size - 2] = g[g.size - 2] + g.removeAt(g.size - 1)
    return g.chunked((g.size + 2) / 3).joinToString("\n") { it.joinToString(" ") }
}

private fun short(s: String, keep: Int = 10) = if (s.length <= keep * 2 + 1) s else "${s.take(keep)}…${s.takeLast(6)}"

private fun whenText(unix: Long): String =
    java.time.format.DateTimeFormatter.ofPattern("d MMM yyyy, HH:mm").withZone(java.time.ZoneId.systemDefault())
        .format(java.time.Instant.ofEpochSecond(unix))

/** Mining on this computer pays the phone's mining key: it finds blocks, only the phone can spend them. */
@Composable
private fun MineCard(m: DesktopModel) {
    val p = LocalPalette.current
    val mi = m.mining
    val on = mi?.on == true
    Box(Modifier.widthIn(max = 808.dp)) { Card {
        Text("MINE FOR YOUR PHONE", style = Type.label, color = p.metal)
        Spacer(Modifier.height(8.dp))
        when {
            m.network == org.rupaya.wallet.Network.MAINNET ->
                Text("Mining opens with the main network on launch day.", style = Type.body, color = p.mute)
            m.canMine == false -> {
                Text("This pairing has no mining key. To mine, start this app with a new data folder (\u2011\u2011datadir) and pair it with the code your phone shows now.",
                    style = Type.body, color = p.mute)
            }
            else -> {
                Text(
                    "Blocks this computer finds pay your phone's mining key. This computer cannot spend them; " +
                        "your phone sees them once a block holds them.",
                    style = Type.body, color = p.mute,
                )
                Spacer(Modifier.height(14.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(18.dp), verticalAlignment = Alignment.CenterVertically) {
                    if (on) Secondary("Stop mining", enabled = !m.busy) { m.mine(false) }
                    else Primary("Start mining", enabled = !m.busy && m.canMine == true) { m.mine(true) }
                    Text(
                        when {
                            mi == null || !on -> "Off · would use ${m.threads} of ${Runtime.getRuntime().availableProcessors()} processor threads"
                            mi.problem == 1 -> "Waiting for the node"
                            mi.problem == 2 -> "Waiting for a block to build on"
                            mi.problem == 3 -> "Not enough memory to mine"
                            else -> "Mining for your phone · ${mi.threads} threads · ${mi.blocks} ${if (mi.blocks == 1L) "block" else "blocks"} added to the chain" +
                                (if (m.network != org.rupaya.wallet.Network.MAINNET) " · test coins" else "")
                        },
                        style = Type.small, color = if (on) p.ink else p.mute,
                    )
                }
                ErrorLine(m.error)
            }
        }
    } }
}

/** The phone's network choice, on the desktop: each network has its own chain and its own pairing. */
@Composable
private fun NetworkPicker(m: DesktopModel) {
    val p = LocalPalette.current
    var pick by remember { mutableStateOf<org.rupaya.wallet.Network?>(null) }
    val words = mapOf(
        "testnet" to "Public test network · test coins",
        "regtest" to "Practice chain · on this computer, for developers",
        "mainnet" to "Main network · real coins",
    )
    Column {
        org.rupaya.wallet.Network.ALL.forEach { net ->
            val on = net == m.network
            Row(
                Modifier.widthIn(max = 520.dp).fillMaxWidth().clip(RoundedCornerShape(8.dp))
                    .clickable(enabled = net.ready && !on) { pick = net }.padding(vertical = 10.dp, horizontal = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Column(Modifier.weight(1f)) {
                    Text(words[net.dirName] ?: net.dirName, style = Type.body, color = if (net.ready) p.ink else p.mute)
                    if (!net.ready) Text("Opens on launch day", style = Type.small, color = p.mute)
                }
                if (on) Text("✓", style = Type.body, color = p.accent)
            }
        }
        pick?.let { net ->
            Spacer(Modifier.height(10.dp))
            Text("The app closes and opens again on ${netName(net)}. Each network keeps its own chain and its own pairing; nothing is lost.",
                style = Type.small, color = p.ink, modifier = Modifier.widthIn(max = 520.dp))
            Spacer(Modifier.height(10.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Primary("Switch to ${netName(net)}") { m.switchTo(net) }
                Secondary("Cancel") { pick = null }
            }
        }
    }
}

/** One name per network on every screen; the picker adds what each one is. */
private fun netName(n: org.rupaya.wallet.Network) = when (n.dirName) {
    "regtest" -> "practice chain"; "testnet" -> "public test network"; "mainnet" -> "main network"; else -> n.dirName
}

/** A quiet "Network: x" line that opens the picker, for the screens before the vault opens. */
@Composable
private fun NetworkLine(m: DesktopModel) {
    val p = LocalPalette.current
    var open by remember { mutableStateOf(false) }
    Column(horizontalAlignment = Alignment.CenterHorizontally) {
        Text("Network: ${netName(m.network)}  ${if (open) "▴" else "▾"}", style = Type.small, color = p.accent,
            modifier = Modifier.clickable { open = !open }.padding(8.dp))
        if (open) NetworkPicker(m)
    }
}

// ---------------------------------------------------------------- parts

@Composable
private fun Stat(label: String, value: String) {
    val p = LocalPalette.current
    Column(Modifier.width(190.dp).clip(RoundedCornerShape(12.dp)).background(p.panel).padding(20.dp)) {
        Text(label.uppercase(), style = Type.label, color = p.mute)
        Spacer(Modifier.height(6.dp))
        Text(value, style = Type.title, color = p.ink)
    }
}

@Composable
private fun Card(content: @Composable () -> Unit) {
    val p = LocalPalette.current
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(14.dp)).background(p.panel).border(1.dp, p.rule, RoundedCornerShape(14.dp)).padding(22.dp)) {
        content()
    }
}

@Composable
private fun Step(n: Int, text: String) {
    val p = LocalPalette.current
    Row(Modifier.padding(vertical = 6.dp), verticalAlignment = Alignment.Top) {
        Box(Modifier.size(26.dp).clip(RoundedCornerShape(13.dp)).border(1.5.dp, p.metal, RoundedCornerShape(13.dp)), contentAlignment = Alignment.Center) {
            Text("$n", style = Type.small, color = p.metal)
        }
        Spacer(Modifier.width(14.dp))
        Text(text, style = Type.body, color = p.ink, modifier = Modifier.padding(top = 1.dp))
    }
}

@Composable
private fun Code(text: String) {
    val p = LocalPalette.current
    Text(text, style = Type.mono, color = p.ink, softWrap = false, maxLines = 1,
        modifier = Modifier.padding(start = 40.dp, top = 2.dp, bottom = 6.dp).clip(RoundedCornerShape(8.dp)).background(p.panel)
            .border(1.dp, p.rule, RoundedCornerShape(8.dp)).padding(horizontal = 12.dp, vertical = 8.dp))
}

@Composable
private fun Field(
    value: String, change: (String) -> Unit, label: String,
    secret: Boolean = false, mono: Boolean = false, lines: Int = 1, onEnter: (() -> Unit)? = null,
) {
    val p = LocalPalette.current
    OutlinedTextField(
        value, change, label = { Text(label, style = Type.small) },
        textStyle = if (mono) Type.mono.copy(color = p.ink) else Type.body.copy(color = p.ink),
        singleLine = lines == 1, minLines = lines, maxLines = if (lines == 1) 1 else 6,
        visualTransformation = if (secret) PasswordVisualTransformation() else androidx.compose.ui.text.input.VisualTransformation.None,
        keyboardActions = androidx.compose.foundation.text.KeyboardActions(onDone = { onEnter?.invoke() }),
        colors = OutlinedTextFieldDefaults.colors(focusedBorderColor = p.accent, unfocusedBorderColor = p.rule, focusedLabelColor = p.accent, unfocusedLabelColor = p.mute, cursorColor = p.accent),
        modifier = Modifier.fillMaxWidth(),
    )
}

@Composable
private fun Primary(text: String, enabled: Boolean = true, click: () -> Unit) {
    val p = LocalPalette.current
    Box(
        Modifier.clip(RoundedCornerShape(10.dp)).background(if (enabled) p.accent else p.rule)
            .clickable(enabled = enabled, onClick = click).padding(horizontal = 26.dp, vertical = 15.dp),
    ) { Text(text, style = Type.button, color = if (enabled) p.onAccent else p.mute, maxLines = 1, softWrap = false) }
}

@Composable
private fun Secondary(text: String, enabled: Boolean = true, click: () -> Unit) {
    val p = LocalPalette.current
    Box(
        Modifier.clip(RoundedCornerShape(10.dp)).border(1.5.dp, p.accent, RoundedCornerShape(10.dp))
            .clickable(enabled = enabled, onClick = click).padding(horizontal = 26.dp, vertical = 13.5.dp),
    ) { Text(text, style = Type.button, color = p.accent, maxLines = 1, softWrap = false) }
}

@Composable
private fun ErrorLine(text: String?) {
    val p = LocalPalette.current
    if (text != null) Text(
        when (text) {
            "BAD_PASSPHRASE" -> "That passphrase does not open this strong box."
            "SHORT_PASSPHRASE" -> "Use at least 8 characters."
            "NOT_WATCH" -> "This folder holds a full wallet with its 24 words. The strong box opens only a watch-only pairing. Use another folder (\u2011\u2011datadir)."
            "BAD_CONFIG" -> "That is not a whole pairing code for this network. Copy it again on the phone."
            "BAD_CHECK" -> "This code changed on the way: a character is missing or different. Copy it again on the phone."
            "ALREADY_KNOWN" -> "This computer is already paired."
            else -> if (Regex("^[A-Z_]+$").matches(text)) "That did not work (${text.lowercase().replace('_', ' ')}). Nothing was sent." else text
        },
        style = Type.small, color = p.danger, modifier = Modifier.padding(top = 12.dp),
    )
}

/** A QR code drawn module by module on a light tile, so phone cameras read it in any look. */
@Composable
private fun Qr(q: QrMatrix?, size: Dp) {
    val p = LocalPalette.current
    Box(Modifier.size(size).clip(RoundedCornerShape(18.dp)).background(Color(0xFFFFFDF8)).border(6.dp, p.metal.copy(alpha = 0.6f), RoundedCornerShape(18.dp)).padding(26.dp)) {
        if (q == null) return@Box
        Canvas(Modifier.fillMaxSize()) {
            val cell = this.size.minDimension / q.width
            for (y in 0 until q.width) for (x in 0 until q.width)
                if (q.dark(x, y)) drawRect(Color(0xFF140F33), Offset(x * cell, y * cell), Size(cell + 0.5f, cell + 0.5f))
        }
    }
}

@Composable
private fun display() = if (LocalCompact.current) Type.display.copy(fontSize = 32.sp, lineHeight = 38.sp) else Type.display

fun fmtInt(n: Int): String = Amount.format(n.toLong() * Amount.PAISA_PER_RUPX)
