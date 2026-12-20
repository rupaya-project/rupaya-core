package org.rupaya.wallet.ui

import android.content.Intent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.isImeVisible
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.ui.semantics.Role
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.rupaya.wallet.Amount
import org.rupaya.wallet.AppModel
import org.rupaya.wallet.BackupQuiz
import org.rupaya.wallet.Network
import org.rupaya.wallet.Payment
import org.rupaya.wallet.R
import org.rupaya.wallet.Screen

/* ---------- shared pieces ---------- */

@Composable
private fun pal() = LocalPalette.current

/** Messages arrive as codes from the C core (BAD_PASSPHRASE) or the model (quiz_wrong). */
@Composable
fun message(code: String): String {
    val ctx = LocalContext.current
    val id = ctx.resources.getIdentifier(code, "string", ctx.packageName)
    return if (id != 0) stringResource(id) else stringResource(R.string.error_generic, code)
}

@OptIn(androidx.compose.foundation.layout.ExperimentalLayoutApi::class)
@Composable
fun Page(scroll: Boolean = true, content: @Composable () -> Unit) {
    val p = pal()
    val state = rememberScrollState()
    val ime = WindowInsets.isImeVisible
    // with the keyboard up, keep the end of the page (the button and any error) in sight on small phones
    LaunchedEffect(ime, state.maxValue) { if (ime && scroll) state.animateScrollTo(state.maxValue) }
    Box(Modifier.fillMaxSize().background(p.bg).safeDrawingPadding().imePadding()) {
        Column(
            Modifier.fillMaxSize().then(if (scroll) Modifier.verticalScroll(state) else Modifier)
                .padding(horizontal = 24.dp, vertical = 20.dp),
        ) { content() }
    }
}

@Composable
fun Primary(text: String, enabled: Boolean = true, busy: Boolean = false, onClick: () -> Unit) {
    val p = pal()
    Button(
        onClick = { if (!busy) onClick() }, enabled = enabled,
        modifier = Modifier.fillMaxWidth().heightIn(min = 56.dp),
        shape = RoundedCornerShape(4.dp),
        colors = ButtonDefaults.buttonColors(containerColor = p.accent, contentColor = p.onAccent,
            disabledContainerColor = p.rule, disabledContentColor = p.mute),
    ) {
        if (busy) Spinner(p.onAccent) else Text(text, style = Type.button)
    }
}

@Composable
fun Secondary(text: String, enabled: Boolean = true, onClick: () -> Unit) {
    val p = pal()
    OutlinedButton(
        onClick = onClick, enabled = enabled,
        modifier = Modifier.fillMaxWidth().heightIn(min = 56.dp),
        shape = RoundedCornerShape(4.dp),
        border = BorderStroke(1.dp, if (enabled) p.accent else p.rule),
        colors = ButtonDefaults.outlinedButtonColors(contentColor = p.ink, disabledContentColor = p.mute),
    ) { Text(text, style = Type.button) }
}

@Composable
fun Spinner(color: Color, size: Int = 22) {
    val t = rememberInfiniteTransition(label = "spin")
    val a by t.animateFloat(0f, 360f, infiniteRepeatable(tween(1400, easing = LinearEasing)), label = "a")
    Canvas(Modifier.size(size.dp)) { rotate(a) { khatam(center, this.size.minDimension / 2f * 0.96f, color, this.size.minDimension / 14f) } }
}

@Composable
fun Heading(text: String) {
    Text(text, style = Type.display, color = pal().ink, modifier = Modifier.semantics { heading() })
}

@Composable
fun Body(text: String, color: Color = pal().mute) {
    Text(text, style = Type.body, color = color)
}

@Composable
fun ErrorLine(code: String?, reserve: Boolean = false) {
    if (code != null || reserve) { // reserve: keep one line so the button below does not jump when an error appears
        Spacer(Modifier.height(12.dp))
        Text(code?.let { message(it) } ?: "", style = Type.body, color = pal().danger, minLines = 1)
    }
}

@Composable
fun BackRow(onBack: () -> Unit, title: String? = null) {
    val p = pal()
    Row(Modifier.fillMaxWidth().padding(bottom = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(
            Modifier.size(48.dp).clip(RoundedCornerShape(24.dp)).clickable(onClick = onBack)
                .semantics { contentDescription = "back" },
            contentAlignment = Alignment.Center,
        ) {
            Canvas(Modifier.size(20.dp)) {
                // A chevron pointing to the start edge; mirrored with the layout in right-to-left.
                val w = 2.dp.toPx()
                val rtl = layoutDirection == LayoutDirection.Rtl
                val x0 = if (rtl) size.width * 0.35f else size.width * 0.65f
                val x1 = if (rtl) size.width * 0.65f else size.width * 0.35f
                drawLine(p.ink, Offset(x0, size.height * 0.15f), Offset(x1, size.height * 0.5f), w)
                drawLine(p.ink, Offset(x1, size.height * 0.5f), Offset(x0, size.height * 0.85f), w)
            }
        }
        if (title != null) Text(title, style = Type.title, color = p.ink, modifier = Modifier.padding(start = 4.dp))
    }
}

@Composable
fun Field(value: String, onChange: (String) -> Unit, label: String, secret: Boolean = false, mono: Boolean = false,
          minLines: Int = 1, last: Boolean = false, isError: Boolean = false, onDone: () -> Unit = {},
          keyboard: KeyboardType? = null, trailing: (@Composable () -> Unit)? = null) {
    val p = pal()
    var shown by remember { mutableStateOf(false) }
    OutlinedTextField(
        value = value, onValueChange = onChange, label = { Text(label) }, isError = isError,
        trailingIcon = if (secret) {
            { TextButton(onClick = { shown = !shown }) { Text(stringResource(if (shown) R.string.hide else R.string.show), color = p.accent) } }
        } else trailing,
        modifier = Modifier.fillMaxWidth(), minLines = minLines, singleLine = minLines == 1,
        textStyle = if (mono) Type.mono.copy(color = p.ink) else Type.body.copy(color = p.ink),
        visualTransformation = if (secret && !shown) PasswordVisualTransformation() else androidx.compose.ui.text.input.VisualTransformation.None,
        keyboardOptions = KeyboardOptions(
            // Secrets and the 24 words use the password keyboard, and "nm" asks it not to learn them.
            keyboardType = keyboard ?: if (secret || mono) KeyboardType.Password else KeyboardType.Ascii,
            capitalization = KeyboardCapitalization.None, autoCorrectEnabled = false,
            platformImeOptions = if (secret || mono) androidx.compose.ui.text.input.PlatformImeOptions("nm") else null,
            imeAction = if (last) ImeAction.Done else ImeAction.Next,
        ),
        keyboardActions = androidx.compose.foundation.text.KeyboardActions(onDone = { onDone() }),
        colors = OutlinedTextFieldDefaults.colors(
            focusedBorderColor = p.accent, unfocusedBorderColor = p.rule, focusedLabelColor = p.accent,
            unfocusedLabelColor = p.mute, cursorColor = p.accent,
        ),
        shape = RoundedCornerShape(4.dp),
    )
}

/** Addresses, amounts and the 24 words read left to right in every language (design section 3). */
@Composable
fun Ltr(content: @Composable () -> Unit) = CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Ltr, content = content)

/* ---------- Welcome ---------- */

@Composable
fun WelcomeScreen(m: AppModel) {
    val p = pal()
    val rise = remember { Animatable(0f) }
    LaunchedEffect(Unit) { rise.animateTo(1f, tween(900, easing = FastOutSlowInEasing)) }
    Box(Modifier.fillMaxSize().background(p.bg)) {
        Lattice(p.accent.copy(alpha = if (p.dark) 0.07f else 0.10f), Modifier.fillMaxSize())
        Box(Modifier.fillMaxSize().background(
            androidx.compose.ui.graphics.Brush.verticalGradient(listOf(Color.Transparent, p.bg.copy(alpha = 0.92f), p.bg)),
        ))
        Column(Modifier.fillMaxSize().safeDrawingPadding().padding(24.dp), horizontalAlignment = Alignment.Start) {
            Spacer(Modifier.weight(1f))
            Mark(84.dp, p.logo, Modifier.graphicsLayer { alpha = rise.value; translationY = (1f - rise.value) * 24.dp.toPx() })
            Spacer(Modifier.height(28.dp))
            Text("RUPAYA", style = Type.wordmark, color = p.ink, modifier = Modifier.semantics { heading() })
            Spacer(Modifier.height(6.dp))
            Text(stringResource(R.string.tagline), style = Type.title.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.Normal), color = p.mute)
            Spacer(Modifier.height(40.dp))
            m.notice?.let {
                Text(message(it), style = Type.small, color = p.danger, modifier = Modifier.padding(bottom = 16.dp))
            }
            Primary(stringResource(R.string.create)) { m.notice = null; m.go(Screen.CreatePass) }
            Spacer(Modifier.height(12.dp))
            Secondary(stringResource(R.string.restore)) { m.notice = null; m.go(Screen.RestoreWords) }
            Spacer(Modifier.height(24.dp))
            Text(stringResource(R.string.no_server), style = Type.small, color = p.mute)
            Spacer(Modifier.height(6.dp))
            Text(stringResource(R.string.words_are_money), style = Type.small, color = p.mute)
        }
    }
}

/* ---------- Passphrase (create and restore) ---------- */

@Composable
fun PassScreen(m: AppModel, restoring: Boolean = false, onSubmit: suspend (String, String) -> Unit) {
    val scope = rememberCoroutineScope()
    var a by remember { mutableStateOf("") }
    var b by remember { mutableStateOf("") }
    val submit: () -> Unit = { scope.launch { onSubmit(a, b) } }
    Page {
        BackRow({ m.back() })
        Mark(40.dp, pal().logo)
        Spacer(Modifier.height(16.dp))
        Heading(stringResource(if (restoring) R.string.restore_pass_title else R.string.pass_title))
        Spacer(Modifier.height(8.dp))
        Body(stringResource(if (restoring) R.string.restore_pass_body else R.string.pass_body))
        Spacer(Modifier.height(24.dp))
        Field(a, { a = it }, stringResource(R.string.pass_label), secret = true)
        Spacer(Modifier.height(12.dp))
        Field(b, { b = it }, stringResource(R.string.pass_again), secret = true, last = true, onDone = submit)
        ErrorLine(m.error)
        Spacer(Modifier.height(24.dp))
        Primary(stringResource(R.string.continue_), busy = m.busy, onClick = submit)
        if (m.busy) {
            Text(stringResource(R.string.working), style = Type.small, color = pal().mute,
                modifier = Modifier.fillMaxWidth().padding(top = 10.dp), textAlign = TextAlign.Center)
        }
    }
}

/* ---------- Backup and quiz ---------- */

@Composable
fun BackupScreen(m: AppModel) {
    val p = pal()
    val words = m.words ?: return
    Page {
        Heading(stringResource(R.string.backup_title))
        Spacer(Modifier.height(16.dp))
        Row(
            Modifier.fillMaxWidth().clip(RoundedCornerShape(4.dp)).background(p.danger.copy(alpha = 0.14f))
                .border(1.dp, p.danger.copy(alpha = 0.6f), RoundedCornerShape(4.dp)).padding(14.dp),
        ) { Text(stringResource(R.string.backup_warning), style = Type.body, color = p.ink) }
        Spacer(Modifier.height(20.dp))
        Ltr {
            Column(
                Modifier.fillMaxWidth().clip(RoundedCornerShape(4.dp)).background(p.panel)
                    .border(1.dp, p.rule, RoundedCornerShape(4.dp)).padding(vertical = 10.dp, horizontal = 14.dp),
            ) {
                for (row in 0 until 12) {
                    Row(Modifier.fillMaxWidth().padding(vertical = 5.dp)) {
                        for (col in 0 until 2) {
                            val i = col * 12 + row // numbered down each column, as people write on paper
                            Row(Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
                                Text("%2d".format(i + 1), style = Type.mono.copy(fontSize = 13.sp), color = p.mute,
                                    modifier = Modifier.width(28.dp))
                                Text(words[i], style = Type.mono.copy(fontSize = 17.sp), color = p.ink)
                            }
                        }
                    }
                }
            }
        }
        Spacer(Modifier.height(24.dp))
        Primary(stringResource(R.string.backup_done)) { m.wroteThemDown() }
    }
}

@Composable
fun QuizScreen(m: AppModel, quiz: BackupQuiz) {
    val answers = remember(quiz) { mutableStateListOf("", "", "") }
    Page {
        BackRow({ m.back() })
        Heading(stringResource(R.string.quiz_title))
        Spacer(Modifier.height(8.dp))
        Body(stringResource(R.string.quiz_body))
        Spacer(Modifier.height(24.dp))
        Ltr {
            Column {
                quiz.positions.forEachIndexed { k, pos ->
                    Field(answers[k], { answers[k] = it }, stringResource(R.string.quiz_word, pos + 1), mono = true,
                        last = k == 2, isError = m.error == "quiz_wrong" && k in quiz.wrong(answers), onDone = { m.checkQuiz(quiz, answers.toList()) })
                    Spacer(Modifier.height(12.dp))
                }
            }
        }
        ErrorLine(m.error)
        if (m.error == "quiz_wrong") {
            Spacer(Modifier.height(8.dp))
            Secondary(stringResource(R.string.quiz_show_again)) { m.go(Screen.Backup) }
        }
        Spacer(Modifier.height(16.dp))
        Primary(stringResource(R.string.quiz_check), enabled = answers.all { it.isNotBlank() }) { m.checkQuiz(quiz, answers.toList()) }
    }
}

/* ---------- Restore and unlock ---------- */

@Composable
fun RestoreWordsScreen(m: AppModel) {
    var text by remember { mutableStateOf("") }
    val list = text.trim().split(Regex("\\s+")).filter { it.isNotEmpty() }
    val n = list.size
    val unknown = m.mnemonic?.unknown(list).orEmpty().filter { it < 24 }
    Page {
        BackRow({ m.back() })
        Heading(stringResource(R.string.restore_title))
        Spacer(Modifier.height(8.dp))
        Body(stringResource(R.string.restore_body))
        if (m.wallet.exists()) {
            Spacer(Modifier.height(8.dp))
            Body(stringResource(R.string.restore_replace_body), pal().ink)
        }
        Spacer(Modifier.height(20.dp))
        Ltr { Field(text, { text = it }, stringResource(R.string.restore_label), mono = true, minLines = 6) }
        Text(stringResource(R.string.restore_count, n), style = Type.small, color = if (n == 24 && unknown.isEmpty()) pal().good else pal().mute,
            modifier = Modifier.padding(top = 6.dp))
        unknown.firstOrNull()?.let {
            Text(stringResource(R.string.word_not_known, it + 1, list[it]), style = Type.small, color = pal().danger, modifier = Modifier.padding(top = 4.dp))
        }
        ErrorLine(m.error)
        Spacer(Modifier.height(20.dp))
        Primary(stringResource(R.string.continue_), enabled = n == 24 && unknown.isEmpty()) { m.restoreWords(text) }
    }
}

@Composable
fun UnlockScreen(m: AppModel) {
    val scope = rememberCoroutineScope()
    var a by remember { mutableStateOf("") }
    val submit: () -> Unit = { scope.launch { m.unlock(a) } }
    Page {
        Spacer(Modifier.height(48.dp))
        Mark(64.dp, pal().logo)
        Spacer(Modifier.height(24.dp))
        Heading(stringResource(R.string.unlock_title))
        Spacer(Modifier.height(24.dp))
        Field(a, { a = it }, stringResource(R.string.pass_label), secret = true, last = true, onDone = submit)
        ErrorLine(m.error, reserve = true)
        Spacer(Modifier.height(24.dp))
        Primary(stringResource(R.string.unlock), enabled = a.isNotEmpty(), busy = m.busy, onClick = submit)
        Spacer(Modifier.height(12.dp))
        TextButton(onClick = { m.go(Screen.RestoreWords) }, modifier = Modifier.fillMaxWidth().heightIn(min = 48.dp)) {
            Text(stringResource(R.string.forgot_pass), style = Type.body, color = pal().accent, textAlign = TextAlign.Center)
        }
    }
}

/* ---------- Home ---------- */

@Composable
fun SyncLine(m: AppModel) {
    val p = pal()
    val i = m.info
    val (text, color, progress) = when {
        !m.nodeUp -> Triple(stringResource(R.string.sync_node_down), p.danger, null)
        i == null -> Triple(stringResource(R.string.sync_starting), p.mute, null)
        i.peers == 0 -> Triple(stringResource(R.string.sync_peers), p.mute, null)
        i.height < i.headers -> {
            val pct = (i.height * 100L / maxOf(1, i.headers)).toInt()
            Triple(stringResource(R.string.sync_checking, i.height, i.headers, pct), p.accent, i.height / maxOf(1f, i.headers.toFloat()))
        }
        else -> Triple(stringResource(R.string.sync_done, i.height), p.good, 1f)
    }
    Column(Modifier.fillMaxWidth()) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            val t = rememberInfiniteTransition(label = "pulse")
            val a by t.animateFloat(0.35f, 1f, infiniteRepeatable(tween(900), RepeatMode.Reverse), label = "a")
            Canvas(Modifier.size(10.dp)) { drawCircle(color.copy(alpha = if (progress == 1f) 1f else a)) }
            Spacer(Modifier.width(10.dp))
            Text(text, style = Type.small, color = color)
        }
        if (progress != null && progress < 1f) {
            Spacer(Modifier.height(8.dp))
            Canvas(Modifier.fillMaxWidth().height(3.dp)) {
                drawRect(p.rule)
                drawRect(color, size = Size(size.width * progress, size.height))
            }
        }
    }
}

@Composable
fun HomeScreen(m: AppModel) {
    val p = pal()
    LaunchedEffect(Unit) {
        while (true) {
            m.refresh()
            delay(4000)
        }
    }
    val total = m.balance?.total
    // The total settles like a ledger being written: it counts to the new value.
    val shown = remember { Animatable(0f) }
    LaunchedEffect(total) {
        if (total != null) shown.animateTo(total.toFloat(), tween(if (shown.value == 0f) 600 else 1400, easing = FastOutSlowInEasing))
    }
    Box(Modifier.fillMaxSize().background(p.bg)) {
        Page {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Mark(26.dp, p.logo)
                Spacer(Modifier.width(10.dp))
                Text("RUPAYA", style = Type.title.copy(fontWeight = androidx.compose.ui.text.font.FontWeight.SemiBold, letterSpacing = 2.5.sp), color = p.ink, modifier = Modifier.weight(1f))
                Box(
                    Modifier.size(48.dp).clip(RoundedCornerShape(24.dp)).clickable { m.go(Screen.Settings) }
                        .semantics { contentDescription = "settings" },
                    contentAlignment = Alignment.Center,
                ) { GearIcon(p.mute) }
            }
            Spacer(Modifier.height(20.dp))
            SyncLine(m)
            Spacer(Modifier.height(28.dp))
            Text(stringResource(R.string.balance).uppercase(), style = Type.label, color = p.mute)
            Spacer(Modifier.height(4.dp))
            val exact = total?.let { Amount.format(it) } ?: "–"
            val animating = total != null && kotlin.math.abs(shown.value - total) > 1f
            val display = if (total == null) "–" else if (animating) Amount.format(shown.value.toLong() / 1_000_000 * 1_000_000) else exact
            Ltr {
                Row(verticalAlignment = Alignment.Bottom, modifier = Modifier.semantics { contentDescription = "$exact RUPX" }) {
                    // Steps down so a long amount (8 decimals, millions) stays on one 360 dp line with RUPX.
                    val size = when { exact.length > 14 -> 36.sp; exact.length > 10 -> 46.sp; else -> 60.sp }
                    Text(display, style = Type.hero.copy(fontSize = size, lineHeight = size * 1.07f), color = p.ink, maxLines = 1)
                    Spacer(Modifier.width(10.dp))
                    Text("RUPX", style = Type.title, color = p.accent, modifier = Modifier.padding(bottom = 8.dp))
                }
            }
            // Say how much of the balance is still under 6 blocks, so the big number never overclaims.
            val arriving = m.arriving
            if (arriving > 0) {
                Text(stringResource(R.string.arriving_total, Amount.format(arriving)), style = Type.small, color = p.accent)
            }
            if (m.wallet.network.dirName != "mainnet") {
                Text(stringResource(R.string.test_coins), style = Type.small, color = p.mute)
            }
            m.balance?.let { b ->
                if (b.spendable != b.total) {
                    Text(stringResource(R.string.spendable, Amount.format(b.spendable)), style = Type.small, color = p.mute)
                }
            }
            Spacer(Modifier.height(28.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Box(Modifier.weight(1f)) { Primary(stringResource(R.string.receive)) { m.go(Screen.Receive) } }
                Box(Modifier.weight(1f)) { Primary(stringResource(R.string.send)) { m.go(Screen.Send) } }
            }
            if (m.notice == "sent") {
                LaunchedEffect(Unit) { delay(6000); if (m.notice == "sent") m.notice = null }
                Text(stringResource(R.string.sent_notice), style = Type.small, color = p.good,
                    modifier = Modifier.fillMaxWidth().padding(top = 10.dp), textAlign = TextAlign.Center)
            }
            if (m.wallet.network.dirName != "mainnet") MiningCard(m)
            Spacer(Modifier.height(28.dp))
            Canvas(Modifier.fillMaxWidth().height(1.dp)) { drawRect(p.rule) }
            Spacer(Modifier.height(16.dp))
            Text(stringResource(R.string.recent).uppercase(), style = Type.label, color = p.mute)
            Spacer(Modifier.height(8.dp))
            if (m.history.isEmpty()) {
                Text(stringResource(R.string.no_payments), style = Type.body, color = p.mute, modifier = Modifier.padding(vertical = 12.dp))
            }
            m.history.take(20).forEach { pay -> PaymentRow(pay) { m.go(Screen.PaymentDetail(pay.txid)) } }
        }
        // The moment: a payment arrives.
        AnimatedVisibility(
            visible = m.justReceived != null, modifier = Modifier.align(Alignment.TopCenter).safeDrawingPadding(),
            enter = slideInVertically { -it } + fadeIn(), exit = slideOutVertically { -it } + fadeOut(),
        ) {
            val pay = m.justReceived
            LaunchedEffect(pay) {
                delay(5000)
                m.justReceived = null
            }
            if (pay != null) ReceivedBanner(pay)
        }
    }
}

/** Test mining: start and stop, threads, hash rate, blocks found. Mined coins arrive as payments. */
@Composable
fun MiningCard(m: AppModel) {
    val p = pal()
    val scope = rememberCoroutineScope()
    val cores = remember { Runtime.getRuntime().availableProcessors() }
    LaunchedEffect(Unit) {
        while (true) {
            m.pollMining()
            delay(2000)
        }
    }
    val s = m.mining
    val on = s?.on == true
    Spacer(Modifier.height(28.dp))
    Canvas(Modifier.fillMaxWidth().height(1.dp)) { drawRect(p.rule) }
    Spacer(Modifier.height(16.dp))
    Text(stringResource(R.string.mining).uppercase(), style = Type.label, color = p.mute)
    Spacer(Modifier.height(8.dp))
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f).semantics { liveRegion = androidx.compose.ui.semantics.LiveRegionMode.Polite }) {
            val pause = m.minePause
            Ltr {
                Text(
                    when {
                        on -> stringResource(R.string.mining_rate, "%.0f".format(m.hashRate))
                        m.mineWanted && pause != null -> message(pause)
                        m.mineWanted -> stringResource(R.string.mining_starting)
                        else -> stringResource(R.string.mining_off)
                    },
                    style = Type.title.copy(fontFeatureSettings = "tnum"),
                    color = if (on) p.good else if (m.mineWanted) p.accent else p.ink,
                )
            }
            if (s != null && (on || s.blocks > 0)) {
                Text(androidx.compose.ui.res.pluralStringResource(R.plurals.mining_blocks, s.blocks.toInt(), s.blocks.toInt()), style = Type.small, color = p.mute)
            }
        }
        // Threads: fewer keeps the phone cool; the miner restarts to change it.
        TextButton(onClick = { m.changeMineThreads(-1, cores) }, enabled = !m.mineWanted && m.mineThreads > 1,
            modifier = Modifier.semantics { contentDescription = "fewer threads" }) { Text("−", style = Type.title, color = p.accent) }
        Text(androidx.compose.ui.res.pluralStringResource(R.plurals.mining_threads, m.mineThreads, m.mineThreads), style = Type.small, color = p.ink)
        TextButton(onClick = { m.changeMineThreads(1, cores) }, enabled = !m.mineWanted && m.mineThreads < cores,
            modifier = Modifier.semantics { contentDescription = "more threads" }) { Text("+", style = Type.title, color = p.accent) }
    }
    if (on && s != null && s.problem != 0) {
        Text(stringResource(when (s.problem) { 1 -> R.string.mining_no_node; 2 -> R.string.mining_syncing; else -> R.string.mining_no_memory }),
            style = Type.small, color = p.danger)
    }
    if (s != null && !on && s.problem == 3) Text(stringResource(R.string.mining_no_memory), style = Type.small, color = p.danger)
    Spacer(Modifier.height(10.dp))
    Secondary(stringResource(if (m.mineWanted) R.string.mining_stop else R.string.mining_start), enabled = !m.busy) {
        scope.launch { if (m.mineWanted) m.stopMining() else m.startMining() }
    }
    Text(stringResource(R.string.mining_note), style = Type.small, color = p.mute, modifier = Modifier.padding(top = 8.dp))
}

@Composable
fun ReceivedBanner(pay: Payment) {
    val p = pal()
    Row(
        Modifier.padding(horizontal = 16.dp, vertical = 8.dp).fillMaxWidth().clip(RoundedCornerShape(6.dp)).background(p.panel)
            .border(1.dp, p.good, RoundedCornerShape(6.dp)).padding(horizontal = 16.dp, vertical = 10.dp)
            .semantics { liveRegion = androidx.compose.ui.semantics.LiveRegionMode.Polite },
        verticalAlignment = Alignment.CenterVertically,
    ) {
        FlowIcon(true, p.good)
        Spacer(Modifier.width(14.dp))
        Text(stringResource(R.string.just_received, Amount.format(pay.amount)), style = Type.title, color = p.ink)
    }
}

@Composable
fun PaymentRow(pay: Payment, onClick: () -> Unit) {
    val p = pal()
    val stateColor = when (pay.state) {
        "CONFIRMED" -> p.good
        "FAILED" -> p.danger
        else -> p.accent
    }
    Row(Modifier.fillMaxWidth().heightIn(min = 48.dp).clickable(onClick = onClick).padding(vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically) {
        FlowIcon(pay.incoming, if (pay.incoming) p.good else p.mute)
        Spacer(Modifier.width(14.dp))
        Column(Modifier.weight(1f)) {
            Text(stringResource(if (pay.incoming) R.string.received else R.string.sent), style = Type.body, color = p.ink)
            val state = message(pay.state)
            // "Confirmed" only once 6 blocks deep; before that it is still arriving (or, sent, confirming).
            val arriving = pay.state == "CONFIRMED" && pay.confirmations < 6
            Text(if (arriving) stringResource(if (pay.incoming) R.string.arriving else R.string.confirming, pay.confirmations) else state,
                style = Type.small, color = if (arriving) p.accent else stateColor)
        }
        Ltr {
            Text((if (pay.incoming) "+" else "−") + Amount.format(pay.amount), style = Type.body.copy(fontSize = 19.sp, fontWeight = androidx.compose.ui.text.font.FontWeight.Medium, fontFeatureSettings = "tnum"),
                color = if (pay.incoming) p.good else p.ink)
        }
    }
    Canvas(Modifier.fillMaxWidth().height(1.dp)) { drawRect(p.rule.copy(alpha = 0.6f)) }
}

@Composable
fun GearIcon(color: Color) {
    Canvas(Modifier.size(22.dp)) {
        // A small khatam doubles as the settings cog: one family of shapes across the app.
        khatam(center, size.minDimension / 2 * 0.92f, color, 1.6.dp.toPx())
    }
}

/* ---------- Receive ---------- */

@Composable
fun ReceiveScreen(m: AppModel) {
    val p = pal()
    val ctx = LocalContext.current
    val clip = LocalClipboardManager.current
    val addr = m.address
    var copied by remember { mutableStateOf(false) }
    Page {
        BackRow({ m.back() }, stringResource(R.string.receive_title))
        Body(stringResource(R.string.receive_body))
        Spacer(Modifier.height(20.dp))
        if (addr == null) { Spinner(p.accent, 40); return@Page }
        val qr = remember(addr) { m.qr(addr) }
        Box(
            Modifier.fillMaxWidth().aspectRatio(1f).clip(RoundedCornerShape(6.dp)).background(Color.White)
                .border(1.dp, p.accent, RoundedCornerShape(6.dp)).padding(18.dp)
                .semantics { contentDescription = "QR code of your address" },
            contentAlignment = Alignment.Center,
        ) {
            if (qr != null) {
                Canvas(Modifier.fillMaxSize()) {
                    val cell = size.minDimension / qr.width
                    for (y in 0 until qr.width) for (x in 0 until qr.width) {
                        if (qr.dark(x, y)) drawRect(Color(0xFF0F0B24), Offset(x * cell, y * cell), Size(cell + 0.5f, cell + 0.5f))
                    }
                    // The Rupaya icon in the middle; ECC level M absorbs the covered modules.
                    val r = cell * 3.2f
                    drawCircle(Color.White, r * 1.25f, center)
                    rupayaLogo(center, r * 1.7f, Color(0xFF231861))
                }
            }
        }
        Spacer(Modifier.height(16.dp))
        Ltr {
            Text(
                addr.chunked(4).joinToString(" "), style = Type.mono.copy(fontSize = 15.sp, lineHeight = 22.sp), color = p.ink,
                modifier = Modifier.fillMaxWidth().clip(RoundedCornerShape(4.dp)).background(p.panel).padding(14.dp),
            )
        }
        Spacer(Modifier.height(16.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            Box(Modifier.weight(1f)) {
                OutlinedButton(
                    onClick = { clip.setText(AnnotatedString(addr)); copied = true },
                    modifier = Modifier.fillMaxWidth().heightIn(min = 56.dp), shape = RoundedCornerShape(4.dp),
                    border = BorderStroke(1.dp, p.accent), colors = ButtonDefaults.outlinedButtonColors(contentColor = p.ink),
                ) {
                    CopyIcon(p.ink)
                    Spacer(Modifier.width(8.dp))
                    Text(stringResource(if (copied) R.string.copied else R.string.copy))
                }
            }
            Box(Modifier.weight(1f)) {
                Primary(stringResource(R.string.share)) {
                    val send = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, addr)
                    ctx.startActivity(Intent.createChooser(send, null))
                }
            }
        }
    }
}

/* ---------- One payment ---------- */

@Composable
fun PaymentDetailScreen(m: AppModel, txid: String) {
    val p = pal()
    val clip = LocalClipboardManager.current
    var copied by remember { mutableStateOf(false) }
    val pay = m.history.firstOrNull { it.txid == txid }
    Page {
        BackRow({ m.back() }, stringResource(R.string.payment_title))
        if (pay == null) { // a reorg can take a payment back out of the list
            Body(stringResource(R.string.payment_gone))
            return@Page
        }
        Text(stringResource(if (pay.incoming) R.string.received else R.string.sent).uppercase(), style = Type.label, color = p.mute)
        Ltr {
            Row(verticalAlignment = Alignment.Bottom) {
                Text((if (pay.incoming) "+" else "−") + Amount.format(pay.amount), style = Type.hero.copy(fontSize = 44.sp, lineHeight = 48.sp),
                    color = if (pay.incoming) p.good else p.ink, maxLines = 1)
                Spacer(Modifier.width(8.dp))
                Text("RUPX", style = Type.title, color = p.accent, modifier = Modifier.padding(bottom = 6.dp))
            }
        }
        Spacer(Modifier.height(16.dp))
        @Composable fun line(label: Int, value: String) {
            Row(Modifier.fillMaxWidth().padding(vertical = 8.dp)) {
                Text(stringResource(label), style = Type.body, color = p.mute, modifier = Modifier.weight(1f))
                Ltr { Text(value, style = Type.body.copy(fontFeatureSettings = "tnum"), color = p.ink) }
            }
            Canvas(Modifier.fillMaxWidth().height(1.dp)) { drawRect(p.rule.copy(alpha = 0.6f)) }
        }
        line(R.string.payment_state, message(pay.state))
        line(R.string.payment_block, pay.height?.let { "%,d".format(it) } ?: stringResource(R.string.payment_no_block))
        line(R.string.payment_confirmations, "%,d".format(pay.confirmations))
        pay.fee?.let { line(R.string.send_fee, Amount.format(it) + " RUPX") }
        Spacer(Modifier.height(20.dp))
        Text(stringResource(R.string.payment_txid).uppercase(), style = Type.label, color = p.mute)
        Spacer(Modifier.height(6.dp))
        Ltr {
            Text(pay.txid.chunked(4).joinToString(" "), style = Type.mono.copy(fontSize = 14.sp, lineHeight = 21.sp), color = p.ink,
                modifier = Modifier.fillMaxWidth().clip(RoundedCornerShape(4.dp)).background(p.panel).padding(12.dp)
                    .semantics { contentDescription = "transaction ID ${pay.txid}" })
        }
        Spacer(Modifier.height(12.dp))
        Secondary(stringResource(if (copied) R.string.copied else R.string.payment_copy_txid)) {
            clip.setText(AnnotatedString(pay.txid))
            copied = true
        }
    }
}

/* ---------- Send ---------- */

@Composable
fun SendScreen(m: AppModel) {
    val p = pal()
    val scope = rememberCoroutineScope()
    val clip = LocalClipboardManager.current
    val submit: () -> Unit = { scope.launch { m.reviewSend() } }
    Page {
        BackRow({ m.back() }, stringResource(R.string.send_title))
        Ltr {
            Field(m.sendTo, { m.enterSendTo(it) }, stringResource(R.string.send_to), mono = true, minLines = 2,
                isError = m.error == "BAD_ADDRESS",
                trailing = {
                    TextButton(onClick = { clip.getText()?.text?.let { m.enterSendTo(it.trim()) } }) {
                        Text(stringResource(R.string.paste), color = p.accent)
                    }
                })
        }
        Spacer(Modifier.height(12.dp))
        Ltr {
            Field(m.sendAmount, { m.sendAmount = it }, stringResource(R.string.send_amount), last = true, onDone = submit,
                keyboard = KeyboardType.Decimal, isError = m.error == "AMOUNT_RANGE" || m.error == "INSUFFICIENT_FUNDS")
        }
        if (m.sendFromSavings) {
            LaunchedEffect(Unit) { m.loadSavings() }
            Text(stringResource(R.string.from_savings).uppercase(), style = Type.label, color = p.accent, modifier = Modifier.padding(top = 10.dp))
            m.savings?.let { Text(stringResource(R.string.savings_ready, Amount.format(it)), style = Type.small, color = p.mute, modifier = Modifier.padding(top = 4.dp)) }
            if (m.savingsShort) Text(stringResource(R.string.SAVINGS_INSUFFICIENT_FUNDS), style = Type.small, color = p.danger, modifier = Modifier.padding(top = 4.dp))
        } else m.balance?.let {
            Text(stringResource(R.string.send_available, Amount.format(it.spendable)), style = Type.small, color = p.mute,
                modifier = Modifier.padding(top = 6.dp))
        }
        ErrorLine(m.error, reserve = true)
        Spacer(Modifier.height(20.dp))
        Primary(stringResource(R.string.send_review), enabled = m.sendTo.isNotBlank() && m.sendAmount.isNotBlank() && !m.savingsShort, busy = m.busy, onClick = submit)
    }
}

@Composable
fun ConfirmSendScreen(m: AppModel, c: Screen.ConfirmSend) {
    val p = pal()
    val scope = rememberCoroutineScope()
    Page {
        BackRow({ m.back() }, stringResource(R.string.send_confirm_title))
        Text(stringResource(R.string.send_amount).uppercase(), style = Type.label, color = p.mute)
        Ltr {
            Row(verticalAlignment = Alignment.Bottom) {
                Text(Amount.format(c.amount), style = Type.hero.copy(fontSize = 44.sp, lineHeight = 48.sp), color = p.ink, maxLines = 1)
                Spacer(Modifier.width(8.dp))
                Text("RUPX", style = Type.title, color = p.accent, modifier = Modifier.padding(bottom = 6.dp))
            }
        }
        Spacer(Modifier.height(16.dp))
        @Composable fun line(label: Int, value: Long, strong: Boolean = false) = Row(Modifier.fillMaxWidth().padding(vertical = 6.dp)) {
            Text(stringResource(label), style = Type.body, color = if (strong) p.ink else p.mute, modifier = Modifier.weight(1f))
            Ltr { Text(Amount.format(value) + " RUPX", style = Type.body.copy(fontFeatureSettings = "tnum"), color = p.ink) }
        }
        line(R.string.send_fee, c.fee)
        if (c.fromSavings) Text(stringResource(R.string.confirm_from_savings), style = Type.small, color = p.accent, modifier = Modifier.padding(bottom = 6.dp))
        Canvas(Modifier.fillMaxWidth().height(1.dp)) { drawRect(p.rule) }
        line(R.string.send_total, c.total, strong = true)
        Spacer(Modifier.height(20.dp))
        Text(stringResource(R.string.send_to).uppercase(), style = Type.label, color = p.mute)
        Spacer(Modifier.height(6.dp))
        // The ends are what people compare against the address they were given (design section 2).
        Ltr {
            Text(c.to.take(8) + " … " + c.to.takeLast(8), style = Type.mono.copy(fontSize = 20.sp), color = p.ink)
        }
        Ltr {
            Text(c.to.chunked(4).joinToString(" "), style = Type.mono.copy(fontSize = 13.sp, lineHeight = 19.sp), color = p.mute,
                modifier = Modifier.fillMaxWidth().padding(top = 8.dp).clip(RoundedCornerShape(4.dp)).background(p.panel).padding(12.dp))
        }
        Spacer(Modifier.height(12.dp))
        Text(stringResource(R.string.send_final), style = Type.small, color = p.mute)
        ErrorLine(m.error, reserve = true)
        Spacer(Modifier.height(16.dp))
        Primary(stringResource(R.string.send_now), busy = m.busy) { scope.launch { m.confirmSend(c) } }
    }
}

/* ---------- Settings ---------- */

@Composable
fun SettingsScreen(m: AppModel) {
    val p = pal()
    var peer by remember { mutableStateOf(m.prefs.peer) }
    Page {
        BackRow({ m.back() }, stringResource(R.string.settings))
        Text(stringResource(R.string.look).uppercase(), style = Type.label, color = p.mute)
        Spacer(Modifier.height(10.dp))
        // One full-width row per look: names never wrap mid-word, even with large text on a small phone.
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            listOf("indigo" to R.string.look_indigo, "brass" to R.string.look_brass, "parchment" to R.string.look_parchment).forEach { (key, label) ->
                val on = m.theme == key
                val sw = paletteFor(key)
                Row(
                    Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).background(sw.bg)
                        .border(if (on) 2.dp else 1.dp, if (on) p.accent else p.rule, RoundedCornerShape(6.dp))
                        .selectable(selected = on, role = Role.RadioButton) { m.chooseTheme(key) }
                        .padding(horizontal = 16.dp, vertical = 14.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Mark(26.dp, sw.logo)
                    Spacer(Modifier.width(14.dp))
                    Text(stringResource(label), style = Type.body, color = sw.ink, modifier = Modifier.weight(1f))
                    if (on) Text("✓", style = Type.body, color = sw.accent)
                }
            }
        }
        Spacer(Modifier.height(28.dp))
        // Ordinary users never need the peer: it sits behind "Advanced".
        var advanced by remember { mutableStateOf(false) }
        TextButton(onClick = { advanced = !advanced }, contentPadding = PaddingValues(0.dp)) {
            Text(stringResource(if (advanced) R.string.advanced_hide else R.string.advanced).uppercase() + if (advanced) "  ▴" else "  ▾", style = Type.label, color = p.accent)
        }
        if (advanced) {
            Text(stringResource(R.string.network).uppercase(), style = Type.label, color = p.mute)
            Spacer(Modifier.height(6.dp))
            val labels = mapOf("mainnet" to R.string.network_mainnet, "testnet" to R.string.network_testnet, "regtest" to R.string.network_regtest)
            Network.ALL.forEach { net ->
                val chosen = m.prefs.network == net.dirName
                Row(
                    Modifier.fillMaxWidth().selectable(selected = chosen, enabled = net.ready, role = Role.RadioButton) { m.setNetwork(net.dirName) }
                        .padding(vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(Modifier.weight(1f)) {
                        Text(stringResource(labels.getValue(net.dirName)), style = Type.body, color = if (net.ready) p.ink else p.mute)
                        if (!net.ready) Text(stringResource(R.string.network_not_yet), style = Type.small, color = p.mute)
                    }
                    if (chosen) Text("✓", style = Type.body, color = p.accent)
                }
            }
            Spacer(Modifier.height(16.dp))
        }
        if (advanced) {
            Text(stringResource(R.string.peer).uppercase(), style = Type.label, color = p.mute)
            Spacer(Modifier.height(6.dp))
            Text(stringResource(R.string.peer_body), style = Type.small, color = p.mute)
            Spacer(Modifier.height(10.dp))
            Ltr { Field(peer, { peer = it }, stringResource(R.string.peer), mono = true, last = true) }
            Spacer(Modifier.height(10.dp))
            Secondary(stringResource(R.string.save)) { m.setPeer(peer) }
        }
        m.notice?.let { Text(message(it), style = Type.small, color = p.good, modifier = Modifier.padding(top = 8.dp)) }
        Spacer(Modifier.height(20.dp))
        Row(
            Modifier.fillMaxWidth().toggleable(value = m.letConnect, role = Role.Switch) { m.chooseLetConnect(it) },
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(Modifier.weight(1f)) {
                Text(stringResource(R.string.let_connect), style = Type.body, color = p.ink)
                Text(stringResource(R.string.let_connect_body), style = Type.small, color = p.mute)
            }
            Spacer(Modifier.width(12.dp))
            androidx.compose.material3.Switch(checked = m.letConnect, onCheckedChange = null)
        }
        Spacer(Modifier.height(20.dp))
        Secondary(stringResource(R.string.pair_computer)) { m.go(Screen.PairComputer) }
        Spacer(Modifier.height(28.dp))
        Text(stringResource(R.string.about).uppercase(), style = Type.label, color = p.mute)
        Spacer(Modifier.height(6.dp))
        val i = m.info
        Text(stringResource(R.string.about_node, m.wallet.network.dirName, i?.height ?: 0), style = Type.body, color = p.ink)
        Text(androidx.compose.ui.res.pluralStringResource(R.plurals.connected_nodes, i?.peers ?: 0, i?.peers ?: 0), style = Type.body, color = p.ink)
        val r = m.reach
        Text(
            when {
                r?.reachable == true && r.external.isNotEmpty() -> stringResource(R.string.reach_yes_at, r.external)
                r?.reachable == true -> stringResource(R.string.reach_yes)
                else -> stringResource(R.string.reach_no)
            },
            style = Type.body, color = if (r?.reachable == true) p.good else p.mute,
        )
        Text("Rupaya 0.1.0 · no analytics, no crash reports", style = Type.small, color = p.mute)
    }
}

/** The code the desktop strong box pastes: public savings keys and the mining key, never a secret. */
@Composable
fun PairComputerScreen(m: AppModel) {
    val p = pal()
    val clip = LocalClipboardManager.current
    var copied by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) { m.loadPairing() }
    Page {
        BackRow({ m.back() }, stringResource(R.string.pair_computer))
        Text(stringResource(R.string.pair_computer_body), style = Type.body, color = p.ink)
        Spacer(Modifier.height(16.dp))
        m.pairing?.let { code ->
            Ltr {
                // About 2,700 characters: the ends are enough to recognise it; Copy takes all of it.
                Text(code.take(40) + " … " + code.takeLast(16), style = Type.mono.copy(fontSize = 13.sp, lineHeight = 19.sp), color = p.mute,
                    modifier = Modifier.fillMaxWidth().clip(RoundedCornerShape(4.dp)).background(p.panel).padding(12.dp))
            }
            Spacer(Modifier.height(16.dp))
            Primary(stringResource(if (copied) R.string.copied else R.string.copy_code)) { clip.setText(AnnotatedString(org.rupaya.wallet.PairingCode.withCheck(code))); copied = true }
        }
        ErrorLine(m.error, reserve = true)
        Spacer(Modifier.height(12.dp))
        Text(stringResource(R.string.pair_computer_safe), style = Type.small, color = p.mute)
    }
}

/* ---------- the app ---------- */

@Composable
fun App(m: AppModel) {
    RupayaTheme(m.theme) {
        when (val s = m.screen) {
            Screen.Welcome -> WelcomeScreen(m)
            Screen.CreatePass -> PassScreen(m) { a, b -> m.create(a, b) }
            Screen.RestoreWords -> RestoreWordsScreen(m)
            is Screen.RestorePass -> PassScreen(m, restoring = true) { a, b -> m.restore(s.words, a, b) }
            Screen.Backup -> BackupScreen(m)
            is Screen.Quiz -> QuizScreen(m, s.quiz)
            Screen.Unlock -> UnlockScreen(m)
            Screen.Home -> HomeScreen(m)
            Screen.Receive -> ReceiveScreen(m)
            Screen.Send -> SendScreen(m)
            is Screen.PaymentDetail -> PaymentDetailScreen(m, s.txid)
            is Screen.ConfirmSend -> ConfirmSendScreen(m, s)
            Screen.Settings -> SettingsScreen(m)
            Screen.PairComputer -> PairComputerScreen(m)
        }
    }
}
