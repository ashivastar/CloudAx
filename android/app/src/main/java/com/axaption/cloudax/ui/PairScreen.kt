@file:OptIn(ExperimentalMaterial3Api::class)

package com.axaption.cloudax.ui

import android.Manifest
import android.content.pm.PackageManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateContentSize
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import com.axaption.cloudax.AppModel
import com.axaption.cloudax.Nav
import com.axaption.cloudax.Nearby
import com.axaption.cloudax.R
import com.axaption.cloudax.Screen
import com.axaption.cloudax.core.Identity
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

// ================================================================ the + sheet

@Composable
fun PairSheet(pending: Int, onDismiss: () -> Unit, onPick: (Int) -> Unit) {
    ModalBottomSheet(onDismissRequest = onDismiss) {
        Column(Modifier.padding(horizontal = 20.dp).padding(bottom = 28.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text("Pair a device", style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.SemiBold)
            Text("Link this phone with your PC, a Chromebox or another phone.", color = MaterialTheme.colorScheme.onSurfaceVariant)
            Spacer(Modifier.height(4.dp))
            SheetOption(R.drawable.ic_download, "Receive pairing request",
                if (pending > 0) "$pending request${if (pending > 1) "s" else ""} waiting · show this phone's IP and code" else "Show this phone's IP address and code, accept requests",
                pending) { onPick(0) }
            SheetOption(R.drawable.ic_upload, "Send pairing request", "Scan this Wi-Fi for devices, or type an IP address", 0) { onPick(1) }
        }
    }
}

@Composable
private fun SheetOption(icon: Int, title: String, sub: String, badge: Int, onClick: () -> Unit) {
    val source = remember { MutableInteractionSource() }
    Row(
        Modifier.fillMaxWidth().pressScale(source, 0.97f).background(MaterialTheme.colorScheme.surfaceContainerHigh, RoundedCornerShape(20.dp))
            .clickable(interactionSource = source, indication = androidx.compose.material3.ripple()) { onClick() }.padding(18.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(52.dp).background(MaterialTheme.colorScheme.primaryContainer, RoundedCornerShape(16.dp)), contentAlignment = Alignment.Center) {
            Ic(icon, MaterialTheme.colorScheme.onPrimaryContainer, 26)
            if (badge > 0) Badge(badge, Modifier.align(Alignment.TopEnd).offset(x = 6.dp, y = (-6).dp))
        }
        Spacer(Modifier.width(16.dp))
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
            Text(sub, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

// ================================================================ Pair screen

@Composable
fun PairScreen(model: AppModel, nav: Nav, startTab: Int) {
    var tab by remember { mutableIntStateOf(startTab) }
    val snack = remember { SnackbarHostState() }
    val scope = rememberCoroutineScope()
    val say: (String) -> Unit = { m -> scope.launch { snack.showSnackbar(m) } }
    val s by model.share.state.collectAsState()
    val pending = s.requests.count { it.state == 0 && it.expiresAt > System.currentTimeMillis() }

    Scaffold(topBar = { TopBar("Pair a device", onBack = nav.back) }, snackbarHost = { SnackbarHost(snack) }) { pad ->
        Column(Modifier.padding(pad).fillMaxSize()) {
            Segmented(listOf("Receive" + if (pending > 0) " ($pending)" else "", "Send"), listOf(R.drawable.ic_download, R.drawable.ic_upload), tab) { tab = it }
            AnimatedContent(
                targetState = tab,
                transitionSpec = {
                    val dir = if (targetState > initialState) 1 else -1
                    (slideInHorizontally { it * dir / 3 } + fadeIn()) togetherWith (slideOutHorizontally { -it * dir / 3 } + fadeOut())
                },
                label = "pairTab",
            ) { t ->
                Column(
                    Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 16.dp).padding(top = 8.dp, bottom = 32.dp),
                    verticalArrangement = Arrangement.spacedBy(14.dp),
                ) {
                    if (t == 0) ReceiveTab(model, say) else SendTab(model, nav, say)
                }
            }
        }
    }
}

/** Two-option switch with a sliding highlight. */
@Composable
private fun Segmented(labels: List<String>, icons: List<Int>, selected: Int, onSelect: (Int) -> Unit) {
    BoxWithConstraints(
        Modifier.padding(horizontal = 16.dp, vertical = 8.dp).fillMaxWidth().height(52.dp)
            .background(MaterialTheme.colorScheme.surfaceContainerHigh, RoundedCornerShape(50)).padding(4.dp),
    ) {
        val w = maxWidth / labels.size
        val x by animateDpAsState(w * selected, label = "seg")
        Box(Modifier.offset(x = x).width(w).fillMaxHeight().background(MaterialTheme.colorScheme.primary, RoundedCornerShape(50)))
        Row(Modifier.fillMaxSize()) {
            labels.forEachIndexed { i, l ->
                val on = i == selected
                val c = if (on) MaterialTheme.colorScheme.onPrimary else MaterialTheme.colorScheme.onSurfaceVariant
                Row(
                    Modifier.weight(1f).fillMaxHeight().clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) { onSelect(i) },
                    horizontalArrangement = Arrangement.Center, verticalAlignment = Alignment.CenterVertically,
                ) {
                    Ic(icons[i], c, 18)
                    Spacer(Modifier.width(8.dp))
                    Text(l, color = c, fontWeight = FontWeight.SemiBold)
                }
            }
        }
    }
}

@Composable
internal fun CopyLine(label: String, value: String, copy: Boolean = true, mono: Boolean = false, say: (String) -> Unit) {
    val clip = LocalClipboardManager.current
    Row(verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text(value, style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.Medium, fontFamily = if (mono) FontFamily.Monospace else null)
        }
        if (copy) {
            val source = remember { MutableInteractionSource() }
            FilledTonalButton(onClick = { clip.setText(AnnotatedString(value)); say("$label copied") }, interactionSource = source, modifier = Modifier.pressScale(source)) {
                Ic(R.drawable.ic_copy, MaterialTheme.colorScheme.onSecondaryContainer, 16); Spacer(Modifier.width(6.dp)); Text("Copy")
            }
        }
    }
}

@Composable
private fun PrimaryButton(text: String, enabled: Boolean = true, modifier: Modifier = Modifier, icon: Int? = null, onClick: () -> Unit) {
    val source = remember { MutableInteractionSource() }
    Button(onClick = onClick, enabled = enabled, interactionSource = source, modifier = modifier.pressScale(source).height(48.dp)) {
        if (icon != null) { Ic(icon, MaterialTheme.colorScheme.onPrimary, 18); Spacer(Modifier.width(8.dp)) }
        Text(text)
    }
}

// ---------------------------------------------------------------- Receive

@Composable
private fun ReceiveTab(model: AppModel, say: (String) -> Unit) {
    val s by model.share.state.collectAsState()
    val ctx = LocalContext.current
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }
    LaunchedEffect(Unit) {
        while (true) {
            now = System.currentTimeMillis()
            if (s.code != null && now > (s.code?.expiresAt ?: 0)) model.cancelPairingCode()
            delay(1000)
        }
    }
    var locGranted by remember { mutableStateOf(ContextCompat.checkSelfPermission(ctx, Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED) }
    val askLoc = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { locGranted = it }
    val requests = s.requests.filter { it.state == 0 && it.expiresAt > now }
    val receiving = s.enabled && s.serverPort > 0

    if (!s.enabled) {
        Panel {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("Receiving is off", style = MaterialTheme.typography.titleMedium)
                Text("Other devices can only reach this phone while it accepts connections on your Wi-Fi (the same switch as Share folders). Nothing is shared until you add a folder.",
                    color = MaterialTheme.colorScheme.onSurfaceVariant)
                PrimaryButton("Turn on receiving", icon = R.drawable.ic_wifi) { model.setSharing(true) }
            }
        }
    }

    // requests need an answer first
    AnimatedVisibility(requests.isNotEmpty()) {
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Section("Waiting for your answer")
            requests.forEach { r ->
                Panel {
                    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Box(Modifier.size(44.dp).background(MaterialTheme.colorScheme.primaryContainer, RoundedCornerShape(14.dp)), contentAlignment = Alignment.Center) {
                                Ic(if (r.platform == "android") R.drawable.ic_phone else R.drawable.ic_computer, MaterialTheme.colorScheme.onPrimaryContainer)
                            }
                            Spacer(Modifier.width(12.dp))
                            Column(Modifier.weight(1f)) {
                                Text("${r.name} wants to pair", style = MaterialTheme.typography.titleMedium, maxLines = 2, overflow = TextOverflow.Ellipsis)
                                Text("${r.platform} · from ${r.ip} · ${((r.expiresAt - now) / 1000).coerceAtLeast(0)} s left",
                                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                            }
                        }
                        Fingerprint(r.fingerprint)
                        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            OutlinedButton(onClick = { model.answerRequest(r.id, false, say) }, modifier = Modifier.weight(1f).height(48.dp)) { Text("Reject") }
                            PrimaryButton("Accept", modifier = Modifier.weight(1f), icon = R.drawable.ic_check) { model.answerRequest(r.id, true, say) }
                        }
                    }
                }
            }
            Text("Only accept a device you are pairing right now, and check its key.", style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }

    Section("This phone")
    Panel {
        Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
            CopyLine("Name", model.phoneName, copy = false, say = say)
            val ip = model.phoneIp()
            CopyLine("IP address", if (ip == null) "Not on Wi-Fi" else if (receiving) "$ip:${s.serverPort}" else "$ip (receiving is off)",
                copy = ip != null && receiving, mono = true, say = say)
            Row(verticalAlignment = Alignment.CenterVertically) {
                val ssid = if (locGranted) model.wifiName() else null
                Column(Modifier.weight(1f)) {
                    Text("Wi-Fi", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    Text(ssid ?: if (locGranted) "Connected (name hidden — turn on Location)" else "Connected", style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.Medium)
                }
                if (!locGranted) TextButton(onClick = { askLoc.launch(Manifest.permission.ACCESS_FINE_LOCATION) }) { Text("Show name") }
            }
            CopyLine("Device key", Identity.fingerprint, mono = true, say = say)
        }
    }

    Section("Chromebox (Chrome)")
    Panel {
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Text("Pair a Chromebox straight with this phone. Send it the CloudAx launcher file (Quick Share, Drive, …) and open the file there: Chrome opens CloudAx on this phone. Then on the Chromebox tap + → Send pairing request and accept it here.",
                color = MaterialTheme.colorScheme.onSurfaceVariant)
            if (!receiving) Text("Turn on receiving first, so the Chromebox can reach this phone.", style = MaterialTheme.typography.bodySmall, color = Warn)
            PrimaryButton("Send launcher to Chromebox", enabled = receiving, icon = R.drawable.ic_upload) {
                val f = model.launcherFile()
                val uri = androidx.core.content.FileProvider.getUriForFile(ctx, ctx.packageName + ".files", f)
                val send = android.content.Intent(android.content.Intent.ACTION_SEND).setType("text/html").putExtra(android.content.Intent.EXTRA_STREAM, uri)
                    .addFlags(android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION)
                ctx.startActivity(android.content.Intent.createChooser(send, "Send CloudAx launcher"))
            }
            Text("Chrome shows a one-time warning for the phone's own certificate: Advanced → Proceed. The Chromebox's shared folders then appear on this phone's Devices tab while its CloudAx tab is open.",
                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }

    Section("Pairing code")
    Panel {
        Column(Modifier.fillMaxWidth().animateContentSize(), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(10.dp)) {
            val code = s.code
            if (code == null) {
                Text("Or create a one-time code and type it on the other device, together with the IP address above.",
                    textAlign = TextAlign.Center, color = MaterialTheme.colorScheme.onSurfaceVariant)
                PrimaryButton("Create pairing code", enabled = receiving, icon = R.drawable.ic_add) { model.newPairingCode() }
            } else {
                val shown = code.code.take(4) + "-" + code.code.drop(4)
                Text(shown, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, fontSize = 40.sp)
                val left = ((code.expiresAt - now) / 1000).coerceAtLeast(0)
                Text("Expires in ${left / 60}:${"%02d".format(left % 60)} · single use", style = MaterialTheme.typography.bodySmall,
                    color = if (left < 60) Warn else MaterialTheme.colorScheme.onSurfaceVariant)
                val clip = LocalClipboardManager.current
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    FilledTonalButton(onClick = { clip.setText(AnnotatedString(shown)); say("Code copied") }) {
                        Ic(R.drawable.ic_copy, MaterialTheme.colorScheme.onSecondaryContainer, 16); Spacer(Modifier.width(6.dp)); Text("Copy code")
                    }
                    TextButton(onClick = { model.newPairingCode() }) { Text("New code") }
                    TextButton(onClick = { model.cancelPairingCode() }) { Text("Cancel") }
                }
            }
        }
    }
    if (requests.isEmpty() && receiving) {
        Note("Waiting for requests. On the other device open CloudAx → Pair a device → Send pairing request and pick this phone.")
    }
    Note("New devices start read-only. Allow uploads and deletes for them in the Share tab.", Warn)
}

// ---------------------------------------------------------------- Send

@Composable
private fun SendTab(model: AppModel, nav: Nav, say: (String) -> Unit) {
    val peers by model.discovery.peers.collectAsState()
    val hits by model.scanHits.collectAsState()
    val scanning by model.scanning.collectAsState()
    val outgoing by model.outgoing.collectAsState()
    val links = model.links
    val scope = rememberCoroutineScope()
    val rows = (peers.map { Nearby(it.id, it.name, it.platform, it.fingerprint, it.ip, it.tlsPort) } + hits)
        .distinctBy { it.id }.filter { it.id != Identity.deviceId }
    var codeFor by remember { mutableStateOf<Nearby?>(null) }
    var confirm by remember { mutableStateOf<Triple<Nearby, String, String>?>(null) } // device, code, seen key

    LaunchedEffect(Unit) { if (hits.isEmpty()) model.scan() }

    Row(verticalAlignment = Alignment.CenterVertically) {
        Text("Devices on this Wi-Fi", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
        val spin = rememberInfiniteTransition(label = "scan")
        val angle by spin.animateFloat(0f, 360f, infiniteRepeatable(tween(900, easing = LinearEasing), RepeatMode.Restart), label = "scanAngle")
        val source = remember { MutableInteractionSource() }
        FilledTonalButton(onClick = { model.scan() }, enabled = !scanning, interactionSource = source, modifier = Modifier.pressScale(source)) {
            Box(Modifier.graphicsLayer { rotationZ = if (scanning) angle else 0f }) {
                Ic(if (scanning) R.drawable.ic_refresh else R.drawable.ic_search, MaterialTheme.colorScheme.onSecondaryContainer, 18)
            }
            Spacer(Modifier.width(6.dp))
            Text(if (scanning) "Scanning…" else "Scan")
        }
    }
    if (rows.isEmpty()) {
        Panel {
            Text(if (scanning) "Looking for CloudAx devices on this Wi-Fi…" else "No devices found. Make sure CloudAx is open on the other device and it accepts connections, or type its IP address below.",
                color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
    rows.forEach { p ->
        val paired = links.any { it.deviceId == p.id }
        Panel {
          Column {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.size(44.dp).background(MaterialTheme.colorScheme.primaryContainer, RoundedCornerShape(14.dp)), contentAlignment = Alignment.Center) {
                    Ic(if (p.platform == "android") R.drawable.ic_phone else R.drawable.ic_computer, MaterialTheme.colorScheme.onPrimaryContainer)
                }
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    Text(p.name, style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text("${p.platform} · ${p.ip}" + when { paired -> " · paired"; p.port > 0 -> ""; else -> " · not accepting" },
                        style = MaterialTheme.typography.bodySmall, color = if (paired) Ok else if (p.port > 0) MaterialTheme.colorScheme.onSurfaceVariant else Warn)
                }
                if (paired) TextButton(onClick = { nav.push(Screen.Device(p.id)) }) { Text("Open") }
            }
            if (!paired) {
                Spacer(Modifier.height(12.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(onClick = { codeFor = p }, enabled = p.port > 0, modifier = Modifier.weight(1f).height(44.dp)) { Text("Use code") }
                    PrimaryButton("Send request", enabled = p.port > 0, modifier = Modifier.weight(1f), icon = R.drawable.ic_upload) {
                        model.sendRequest(p.ip, p.port, p.fingerprint); say("Request sent to ${p.name}")
                    }
                }
            }
          }
        }
    }

    // by address
    Section("Pair by IP address")
    var address by remember { mutableStateOf("") }
    var code by remember { mutableStateOf(TextFieldValue("")) }
    var busy by remember { mutableStateOf(false) }
    Panel {
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Text("Type the address the other device shows under Receive pairing request. Leave the code empty to send a request instead.",
                color = MaterialTheme.colorScheme.onSurfaceVariant)
            OutlinedTextField(address, { address = it }, label = { Text("IP address") }, placeholder = { Text("192.168.1.15:47102") }, singleLine = true,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri), modifier = Modifier.fillMaxWidth())
            CodeField(code) { code = it }
            val hasCode = code.text.count { it.isLetterOrDigit() } == 8
            PrimaryButton(if (busy) "Connecting…" else if (hasCode) "Pair with code" else "Send request", enabled = !busy && address.isNotBlank(),
                modifier = Modifier.fillMaxWidth(), icon = if (hasCode) R.drawable.ic_link else R.drawable.ic_upload) {
                val a = parseAddress(address)
                if (a == null) { say("That doesn't look like an address"); return@PrimaryButton }
                if (!hasCode) { model.sendRequest(a.first, a.second, null); say("Request sent"); return@PrimaryButton }
                busy = true
                scope.launch {
                    runCatching { model.probe(a.first, a.second, null) }
                        .onSuccess { (info, seen) ->
                            if (info.optString("service") != "cloudax-agent" || seen != info.optString("fingerprint")) say("That isn't a CloudAx device.")
                            else confirm = Triple(Nearby(info.optString("id"), info.optString("name"), info.optString("platform"), seen, a.first, a.second), code.text, seen)
                        }
                        .onFailure { say(it.message ?: "Can't reach it") }
                    busy = false
                }
            }
        }
    }

    if (outgoing.isNotEmpty()) {
        Section("Sent requests")
        outgoing.forEach { o ->
            Panel {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Dot(when (o.state) { 2 -> Ok; 3, 4 -> Bad; else -> MaterialTheme.colorScheme.primary })
                    Spacer(Modifier.width(12.dp))
                    Column(Modifier.weight(1f)) {
                        Text("${o.name} · ${o.host}", style = MaterialTheme.typography.titleSmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(o.error ?: listOf("Connecting…", "Waiting — accept it on the other device", "Paired", "Rejected", "Failed")[o.state.coerceIn(0, 4)],
                            style = MaterialTheme.typography.bodySmall, color = if (o.state >= 3) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
            }
        }
    }
    Note("A new pairing is read-only: the other device decides what this phone may change.")

    codeFor?.let { p ->
        var c by remember { mutableStateOf(TextFieldValue("")) }
        AlertDialog(
            onDismissRequest = { codeFor = null },
            title = { Text("Pair with ${p.name}") },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Text("Key", style = MaterialTheme.typography.labelMedium); Fingerprint(p.fingerprint)
                    Text("Check that the key matches the one on ${p.name}, then type the pairing code shown there.", style = MaterialTheme.typography.bodySmall)
                    CodeField(c) { c = it }
                }
            },
            confirmButton = {
                TextButton(enabled = c.text.count { it.isLetterOrDigit() } == 8, onClick = {
                    val code8 = c.text; codeFor = null
                    scope.launch { runCatching { model.pair(p.ip, p.port, p.fingerprint, code8) }.onSuccess { say("Paired with ${it.name}") }.onFailure { say(it.message ?: "Pairing failed") } }
                }) { Text("Pair") }
            },
            dismissButton = { TextButton(onClick = { codeFor = null }) { Text("Cancel") } },
        )
    }
    confirm?.let { (p, c, seen) ->
        AlertDialog(
            onDismissRequest = { confirm = null },
            title = { Text("Pair with ${p.name.ifBlank { p.ip }}?") },
            text = { Column(verticalArrangement = Arrangement.spacedBy(8.dp)) { Text("Its key:"); Fingerprint(seen); Text("Make sure it matches the key shown on that device.") } },
            confirmButton = {
                TextButton(onClick = {
                    confirm = null
                    scope.launch { runCatching { model.pair(p.ip, p.port, seen, c) }.onSuccess { say("Paired with ${it.name}") }.onFailure { say(it.message ?: "Pairing failed") } }
                }) { Text("Pair") }
            },
            dismissButton = { TextButton(onClick = { confirm = null }) { Text("Cancel") } },
        )
    }
}

@Composable
private fun CodeField(value: TextFieldValue, onChange: (TextFieldValue) -> Unit) = OutlinedTextField(
    value = value,
    onValueChange = { v ->
        val c = v.text.uppercase().filter { it.isLetterOrDigit() }.take(8)
        val f = if (c.length > 4) c.take(4) + "-" + c.drop(4) else c
        onChange(TextFieldValue(f, TextRange(f.length)))
    },
    label = { Text("Pairing code (optional)") }, placeholder = { Text("XXXX-XXXX") }, singleLine = true,
    textStyle = MaterialTheme.typography.titleLarge.copy(fontFamily = FontFamily.Monospace),
    keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Characters, keyboardType = KeyboardType.Ascii),
    modifier = Modifier.fillMaxWidth(),
)

internal fun parseAddress(s: String): Pair<String, Int>? {
    val t = s.trim().removePrefix("https://").trimEnd('/')
    if (t.isEmpty()) return null
    val v6 = Regex("""^\[(.+)](?::(\d+))?$""").find(t)
    if (v6 != null) return v6.groupValues[1] to (v6.groupValues[2].toIntOrNull() ?: 47102)
    val i = t.lastIndexOf(':')
    return if (i > 0 && t.count { it == ':' } == 1) t.substring(0, i) to (t.substring(i + 1).toIntOrNull() ?: return null) else t to 47102
}
