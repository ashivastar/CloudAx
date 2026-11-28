@file:OptIn(ExperimentalMaterial3Api::class)

package com.axaption.cloudax.ui

import android.text.format.DateUtils
import android.text.format.Formatter
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.AssistChip
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.axaption.cloudax.AppModel
import com.axaption.cloudax.DeviceStatus
import com.axaption.cloudax.Entry
import com.axaption.cloudax.Nav
import com.axaption.cloudax.R
import com.axaption.cloudax.Screen
import com.axaption.cloudax.TState
import com.axaption.cloudax.Transfer
import com.axaption.cloudax.core.Identity
import com.axaption.cloudax.core.Link
import com.axaption.cloudax.joinPath
import com.axaption.cloudax.net.Peer
import kotlinx.coroutines.launch

// ================================================================ shared bits

@Composable
internal fun Ic(id: Int, tint: Color = MaterialTheme.colorScheme.onSurfaceVariant, size: Int = 22) =
    Icon(painterResource(id), contentDescription = null, tint = tint, modifier = Modifier.size(size.dp))

@Composable
internal fun Section(title: String) =
    Text(title, style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = Modifier.padding(start = 4.dp, top = 18.dp, bottom = 8.dp))

@Composable
internal fun Panel(modifier: Modifier = Modifier, onClick: (() -> Unit)? = null, content: @Composable () -> Unit) {
    val colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.surfaceContainer)
    val shape = RoundedCornerShape(16.dp)
    if (onClick != null) Card(onClick = onClick, modifier = modifier.fillMaxWidth(), shape = shape, colors = colors) { Box(Modifier.padding(16.dp)) { content() } }
    else Card(modifier = modifier.fillMaxWidth(), shape = shape, colors = colors) { Box(Modifier.padding(16.dp)) { content() } }
}

@Composable
internal fun Dot(color: Color) = Box(Modifier.size(9.dp).background(color, CircleShape))

@Composable
internal fun Note(text: String, color: Color = MaterialTheme.colorScheme.primary) {
    Row(
        Modifier.fillMaxWidth().background(color.copy(alpha = 0.12f), RoundedCornerShape(12.dp)).padding(12.dp),
        verticalAlignment = Alignment.Top,
    ) {
        Ic(R.drawable.ic_info, tint = color, size = 18)
        Spacer(Modifier.width(10.dp))
        Text(text, style = MaterialTheme.typography.bodyMedium)
    }
}

@Composable
internal fun Fingerprint(fp: String) = Text(
    fp, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodyMedium,
    modifier = Modifier.fillMaxWidth().background(MaterialTheme.colorScheme.surfaceVariant, RoundedCornerShape(10.dp)).padding(12.dp),
)

internal fun ago(ts: Long): String =
    if (ts <= 0) "never" else DateUtils.getRelativeTimeSpanString(ts, System.currentTimeMillis(), DateUtils.SECOND_IN_MILLIS).toString()

@Composable
internal fun bytes(n: Long): String = Formatter.formatShortFileSize(LocalContext.current, n)

@Composable
internal fun TopBar(title: String, subtitle: String? = null, onBack: (() -> Unit)? = null, actions: @Composable () -> Unit = {}) {
    TopAppBar(
        title = {
            Column {
                Text(title, maxLines = 1, overflow = TextOverflow.Ellipsis)
                if (subtitle != null) Text(subtitle, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        },
        navigationIcon = { if (onBack != null) IconButton(onClick = onBack) { Ic(R.drawable.ic_back, MaterialTheme.colorScheme.onSurface) } },
        actions = { actions() },
    )
}

@Composable
private fun TextPrompt(title: String, initial: String, confirm: String, onDismiss: () -> Unit, onOk: (String) -> Unit) {
    var text by remember { mutableStateOf(initial) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = { OutlinedTextField(text, { text = it }, singleLine = true, modifier = Modifier.fillMaxWidth()) },
        confirmButton = { TextButton(onClick = { onOk(text.trim()) }, enabled = text.isNotBlank()) { Text(confirm) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Cancel") } },
    )
}

@Composable
internal fun Confirm(title: String, text: String, confirm: String, onDismiss: () -> Unit, onOk: () -> Unit) = AlertDialog(
    onDismissRequest = onDismiss,
    title = { Text(title) },
    text = { Text(text) },
    confirmButton = { TextButton(onClick = onOk) { Text(confirm, color = MaterialTheme.colorScheme.error) } },
    dismissButton = { TextButton(onClick = onDismiss) { Text("Cancel") } },
)

// ================================================================ Home

@Composable
fun HomeScreen(model: AppModel, nav: Nav, bottom: @Composable () -> Unit) {
    val peers by model.discovery.peers.collectAsState()
    val links = model.links
    val unpaired = peers.filter { p -> p.platform != "android" && links.none { it.deviceId == p.id } }

    Scaffold(
        topBar = { TopBar("CloudAx", "Your private device network") },
        bottomBar = bottom,
        floatingActionButton = {
            ExtendedFloatingActionButton(onClick = { nav.push(Screen.Pair()) }, icon = { Ic(R.drawable.ic_link, MaterialTheme.colorScheme.onPrimaryContainer) }, text = { Text("Pair a PC") })
        },
    ) { pad ->
        LazyColumn(contentPadding = PaddingValues(16.dp, pad.calculateTopPadding(), 16.dp, pad.calculateBottomPadding() + 88.dp)) {
            item { Section("My devices") }
            if (links.isEmpty()) {
                item {
                    Panel {
                        Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.fillMaxWidth()) {
                            Ic(R.drawable.ic_computer, size = 40)
                            Spacer(Modifier.height(10.dp))
                            Text("No devices paired yet", style = MaterialTheme.typography.titleMedium)
                            Spacer(Modifier.height(6.dp))
                            Text("Open CloudAx on your Windows PC, turn on “Allow phones and devices on this network”, then pair it here.",
                                style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                        }
                    }
                }
            }
            items(links, key = { it.deviceId }) { l ->
                DeviceRow(l, model.status[l.deviceId]) { nav.push(Screen.Device(l.deviceId)) }
                Spacer(Modifier.height(10.dp))
            }

            item { Section("On this Wi-Fi") }
            if (unpaired.isEmpty()) {
                item {
                    Text(
                        if (peers.isEmpty()) "Looking for CloudAx devices… If your PC doesn't appear, pair it by address instead."
                        else "All CloudAx devices on this network are already paired.",
                        style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(4.dp),
                    )
                }
            }
            items(unpaired, key = { "peer-" + it.id }) { p ->
                PeerRow(p) { nav.push(Screen.Pair(p.id)) }
                Spacer(Modifier.height(10.dp))
            }
        }
    }
}

@Composable
private fun DeviceRow(l: Link, s: DeviceStatus?, onClick: () -> Unit) {
    Panel(onClick = onClick) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(44.dp).background(MaterialTheme.colorScheme.primaryContainer, RoundedCornerShape(12.dp)), contentAlignment = Alignment.Center) {
                Ic(R.drawable.ic_computer, MaterialTheme.colorScheme.onPrimaryContainer)
            }
            Spacer(Modifier.width(14.dp))
            Column(Modifier.weight(1f)) {
                Text(l.name, style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                val line = when {
                    s == null || !s.checked -> "Checking…"
                    s.revoked -> "Access removed on the PC"
                    s.online -> "Online · ${s.latencyMs ?: "—"} ms · ${s.folders.size} shared folder${if (s.folders.size == 1) "" else "s"}"
                    else -> "Offline · last seen ${ago(s.lastSeen)}"
                }
                Text(line, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            Dot(when { s == null || !s.checked -> MaterialTheme.colorScheme.outline; s.revoked -> Bad; s.online -> Ok; else -> MaterialTheme.colorScheme.outline })
        }
    }
}

@Composable
private fun PeerRow(p: Peer, onPair: () -> Unit) {
    Panel {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Ic(R.drawable.ic_wifi)
            Spacer(Modifier.width(14.dp))
            Column(Modifier.weight(1f)) {
                Text(p.name, style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(if (p.tlsPort > 0) "${p.ip} · ready to pair" else "${p.ip} · network access is off on this PC",
                    style = MaterialTheme.typography.bodySmall, color = if (p.tlsPort > 0) MaterialTheme.colorScheme.onSurfaceVariant else Warn)
            }
            TextButton(onClick = onPair) { Text("Pair") }
        }
    }
}

// ================================================================ Pair

@Composable
fun PairScreen(model: AppModel, nav: Nav, peerId: String?) {
    val peers by model.discovery.peers.collectAsState()
    val peer = peers.find { it.id == peerId }
    val scope = rememberCoroutineScope()

    var address by remember { mutableStateOf("") }
    var found by remember { mutableStateOf<Triple<String, Int, String>?>(null) } // host, port, fingerprint
    var foundName by remember { mutableStateOf("") }
    var code by remember { mutableStateOf(TextFieldValue("")) }
    var busy by remember { mutableStateOf(false) }
    var error by remember { mutableStateOf<String?>(null) }

    LaunchedEffect(peer?.id, peer?.tlsPort) {
        if (peer != null && peer.tlsPort > 0) {
            found = Triple(peer.ip, peer.tlsPort, peer.fingerprint)
            foundName = peer.name
        }
    }

    fun parseAddress(s: String): Pair<String, Int>? {
        val t = s.trim().removePrefix("https://").trimEnd('/')
        if (t.isEmpty()) return null
        val v6 = Regex("""^\[(.+)](?::(\d+))?$""").find(t)
        if (v6 != null) return v6.groupValues[1] to (v6.groupValues[2].toIntOrNull() ?: 47102)
        val i = t.lastIndexOf(':')
        return if (i > 0 && t.count { it == ':' } == 1) t.substring(0, i) to (t.substring(i + 1).toIntOrNull() ?: return null) else t to 47102
    }

    Scaffold(topBar = { TopBar("Pair a PC", onBack = nav.back) }) { pad ->
        Column(Modifier.padding(pad).padding(16.dp).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            if (peer != null && peer.tlsPort == 0) {
                Note("${peer.name} was found, but it isn't accepting phones yet. On the PC open CloudAx → Pairing and click “Allow on this network”.", Warn)
            }
            if (found == null) {
                Text("Enter the PC's address", style = MaterialTheme.typography.titleMedium)
                Text("Shown in CloudAx on the PC under Settings → Allow phones and devices on this network, e.g. 192.168.1.15:47102.",
                    style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                OutlinedTextField(address, { address = it; error = null }, label = { Text("Address") }, singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri), modifier = Modifier.fillMaxWidth())
                Button(
                    enabled = !busy && address.isNotBlank(),
                    onClick = {
                        val a = parseAddress(address)
                        if (a == null) { error = "That doesn't look like an address"; return@Button }
                        busy = true; error = null
                        scope.launch {
                            runCatching { model.probe(a.first, a.second, null) }
                                .onSuccess { (info, seen) ->
                                    if (info.optString("service") != "cloudax-agent" || seen != info.optString("fingerprint")) error = "That isn't a CloudAx device."
                                    else { found = Triple(a.first, a.second, seen); foundName = info.optString("name") }
                                }
                                .onFailure { error = it.message }
                            busy = false
                        }
                    },
                ) { Text(if (busy) "Connecting…" else "Find PC") }
            } else {
                val (host, port, fp) = found!!
                Panel {
                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Ic(R.drawable.ic_computer, MaterialTheme.colorScheme.primary)
                            Spacer(Modifier.width(10.dp))
                            Column {
                                Text(foundName.ifBlank { "CloudAx PC" }, style = MaterialTheme.typography.titleMedium)
                                Text("$host:$port", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                            }
                        }
                        Text("Key fingerprint", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                        Fingerprint(fp)
                        Text("Check that it matches the fingerprint on the PC's Overview page. This phone will only ever trust this key for this PC.",
                            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
                Text("On the PC: CloudAx → Pairing → Create pairing code. Then type it here.", style = MaterialTheme.typography.bodyMedium)
                OutlinedTextField(
                    value = code,
                    onValueChange = { v ->
                        // Auto-insert the dash, and keep the cursor at the end so typing never lands before it.
                        val c = v.text.uppercase().filter { it.isLetterOrDigit() }.take(8)
                        val f = if (c.length > 4) c.take(4) + "-" + c.drop(4) else c
                        code = TextFieldValue(f, TextRange(f.length))
                        error = null
                    },
                    label = { Text("Pairing code") }, placeholder = { Text("XXXX-XXXX") }, singleLine = true,
                    textStyle = MaterialTheme.typography.headlineSmall.copy(fontFamily = FontFamily.Monospace),
                    keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Characters, keyboardType = KeyboardType.Ascii),
                    modifier = Modifier.fillMaxWidth(),
                )
                Button(
                    enabled = !busy && code.text.count { it.isLetterOrDigit() } == 8,
                    modifier = Modifier.fillMaxWidth(),
                    onClick = {
                        busy = true; error = null
                        scope.launch {
                            runCatching { model.pair(host, port, fp, code.text) }
                                .onSuccess { nav.replace(Screen.Device(it.deviceId)) }
                                .onFailure { error = it.message }
                            busy = false
                        }
                    },
                ) { Text(if (busy) "Pairing…" else "Pair") }
                if (peer == null) TextButton(onClick = { found = null; code = TextFieldValue("") }) { Text("Use a different address") }
            }
            error?.let { Note(it, MaterialTheme.colorScheme.error) }
            Note("A newly paired phone can only browse and download. Allow uploads and deletes for it on the PC under Connected apps.")
        }
    }
}

// ================================================================ Device

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun DeviceScreen(model: AppModel, nav: Nav, id: String) {
    val link = model.links.find { it.deviceId == id }
    if (link == null) {
        LaunchedEffect(Unit) { nav.back() }
        return
    }
    val s = model.status[id]
    var confirmForget by remember { mutableStateOf(false) }
    val scope = rememberCoroutineScope()

    Scaffold(topBar = {
        TopBar(link.name, if (s?.online == true) "Online" else "Offline", nav.back) {
            IconButton(onClick = { scope.launch { model.refresh(link) } }) { Ic(R.drawable.ic_refresh, MaterialTheme.colorScheme.onSurface) }
        }
    }) { pad ->
        LazyColumn(contentPadding = PaddingValues(16.dp, pad.calculateTopPadding(), 16.dp, pad.calculateBottomPadding() + 24.dp)) {
            s?.error?.let { item { Note(it, if (s.revoked) MaterialTheme.colorScheme.error else Warn); Spacer(Modifier.height(8.dp)) } }

            item { Section("Shared folders") }
            if (s?.online == true && s.folders.isEmpty()) {
                item { Note("${link.name} isn't sharing any folders yet. On the PC open CloudAx → Shared folders → Add folder.") }
            }
            items(s?.folders.orEmpty(), key = { it.id }) { f ->
                Panel(onClick = if (s?.online == true && "files.read" in s.permissions) ({ nav.push(Screen.Files(id, f.id, "/")) }) else null) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Ic(R.drawable.ic_folder, MaterialTheme.colorScheme.primary)
                        Spacer(Modifier.width(14.dp))
                        Column(Modifier.weight(1f)) {
                            Text(f.name, style = MaterialTheme.typography.titleMedium)
                            Text(f.path, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                        if (f.readOnly) AssistChip(onClick = {}, label = { Text("Read-only") })
                    }
                }
                Spacer(Modifier.height(10.dp))
            }

            item {
                Section("What this phone may do")
                Panel {
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        listOf("files.read" to "Browse & download", "files.write" to "Upload & edit", "files.delete" to "Delete").forEach { (k, label) ->
                            val on = s?.permissions?.contains(k) == true
                            AssistChip(onClick = {}, label = { Text(label) },
                                leadingIcon = { Ic(if (on) R.drawable.ic_check else R.drawable.ic_close, if (on) Ok else MaterialTheme.colorScheme.outline, 16) })
                        }
                    }
                }
                Text("Change these on the PC: CloudAx → Connected apps. A phone can't raise its own permissions.",
                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(4.dp, 8.dp))
            }

            item {
                Section("Device")
                Panel {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        KV("Windows", s?.os?.ifBlank { null } ?: "—")
                        KV("Address", "${link.host}:${link.port}")
                        KV("Local IP", s?.localIp ?: "—")
                        KV("Response time", s?.latencyMs?.let { "$it ms" } ?: "—")
                        KV("CloudAx", s?.appVersion?.ifBlank { null } ?: "—")
                        KV("Paired", ago(link.pairedAt))
                        Spacer(Modifier.height(4.dp))
                        Text("Key fingerprint (pinned)", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                        Fingerprint(link.fingerprint)
                    }
                }
            }
            item {
                Spacer(Modifier.height(16.dp))
                OutlinedButton(onClick = { confirmForget = true }, modifier = Modifier.fillMaxWidth()) {
                    Text("Remove this PC", color = MaterialTheme.colorScheme.error)
                }
            }
        }
    }
    if (confirmForget) Confirm("Remove ${link.name}?", "This phone forgets the PC and gives up its access. You can pair again any time.", "Remove",
        { confirmForget = false }) { confirmForget = false; model.forget(link); nav.back() }
}

@Composable
internal fun KV(k: String, v: String) = Row {
    Text(k, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.width(120.dp))
    Text(v, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
}

// ================================================================ Files

@Composable
fun FilesScreen(model: AppModel, nav: Nav, screen: Screen.Files) {
    val link = model.links.find { it.deviceId == screen.deviceId }
    val s = model.status[screen.deviceId]
    val folder = s?.folders?.find { it.id == screen.folderId }
    if (link == null) {
        LaunchedEffect(Unit) { nav.back() }
        return
    }
    val path = screen.path
    val scope = rememberCoroutineScope()
    val snack = remember { SnackbarHostState() }
    var entries by remember(path) { mutableStateOf<List<Entry>?>(null) }
    var loadError by remember(path) { mutableStateOf<String?>(null) }
    var reload by remember { mutableStateOf(0) }
    var menuFor by remember { mutableStateOf<Entry?>(null) }
    var renameFor by remember { mutableStateOf<Entry?>(null) }
    var deleteFor by remember { mutableStateOf<Entry?>(null) }
    var newFolder by remember { mutableStateOf(false) }

    val canWrite = folder != null && !folder.readOnly && s.permissions.contains("files.write")
    val canDelete = folder != null && !folder.readOnly && s.permissions.contains("files.delete")

    LaunchedEffect(path, reload) {
        runCatching { model.list(link, screen.folderId, path) }
            .onSuccess { entries = it; loadError = null }
            .onFailure { loadError = it.message }
    }

    fun act(ok: String, block: com.axaption.cloudax.net.Agent.() -> Unit) {
        scope.launch {
            runCatching { model.run(link, block) }
                .onSuccess { snack.showSnackbar(ok); reload++ }
                .onFailure { snack.showSnackbar(it.message ?: "Failed") }
        }
    }

    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
        if (uris.isNotEmpty() && folder != null) {
            model.upload(link, folder, path, uris)
            scope.launch { snack.showSnackbar("Uploading ${uris.size} file${if (uris.size > 1) "s" else ""} — see Transfers") }
        }
    }

    // Refresh the listing when an upload into this folder finishes.
    val transfers by model.transfers.collectAsState()
    val doneUploads = transfers.count { it.upload && it.state == TState.Done }
    LaunchedEffect(doneUploads) { if (doneUploads > 0) reload++ }

    Scaffold(
        topBar = {
            TopBar(folder?.name ?: "Files", if (path == "/") link.name else path, nav.back) {
                if (canWrite) IconButton(onClick = { newFolder = true }) { Ic(R.drawable.ic_add, MaterialTheme.colorScheme.onSurface) }
                IconButton(onClick = { reload++ }) { Ic(R.drawable.ic_refresh, MaterialTheme.colorScheme.onSurface) }
            }
        },
        snackbarHost = { SnackbarHost(snack) },
        floatingActionButton = {
            if (canWrite) ExtendedFloatingActionButton(onClick = { picker.launch(arrayOf("*/*")) },
                icon = { Ic(R.drawable.ic_upload, MaterialTheme.colorScheme.onPrimaryContainer) }, text = { Text("Upload") })
        },
    ) { pad ->
        Column(Modifier.padding(pad).fillMaxSize()) {
            // breadcrumbs
            val parts = path.split('/').filter { it.isNotEmpty() }
            Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                TextButton(onClick = { nav.replace(Screen.Files(screen.deviceId, screen.folderId, "/")) }) { Text(folder?.name ?: "Root") }
                parts.forEachIndexed { i, p ->
                    Text("›", color = MaterialTheme.colorScheme.onSurfaceVariant)
                    TextButton(onClick = { nav.replace(Screen.Files(screen.deviceId, screen.folderId, "/" + parts.take(i + 1).joinToString("/"))) }) { Text(p) }
                }
            }
            HorizontalDivider()
            when {
                loadError != null -> Box(Modifier.padding(16.dp)) { Note(loadError!!, MaterialTheme.colorScheme.error) }
                entries == null -> Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
                entries!!.isEmpty() -> Box(Modifier.fillMaxSize().padding(24.dp), contentAlignment = Alignment.Center) {
                    Text(if (canWrite) "This folder is empty. Tap Upload to send files from this phone." else "This folder is empty.",
                        color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                else -> LazyColumn(contentPadding = PaddingValues(bottom = 96.dp)) {
                    items(entries!!, key = { it.name }) { e ->
                        Row(
                            Modifier.fillMaxWidth().clickable {
                                if (e.dir) nav.push(Screen.Files(screen.deviceId, screen.folderId, joinPath(path, e.name))) else menuFor = e
                            }.padding(horizontal = 16.dp, vertical = 12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Ic(if (e.dir) R.drawable.ic_folder else R.drawable.ic_file, if (e.dir) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant)
                            Spacer(Modifier.width(14.dp))
                            Column(Modifier.weight(1f)) {
                                Text(e.name, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = if (e.dir) FontWeight.Medium else FontWeight.Normal)
                                Text((if (e.dir) "Folder" else bytes(e.size)) + " · " + ago(e.modified),
                                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                            }
                            IconButton(onClick = { menuFor = e }) { Ic(R.drawable.ic_more) }
                        }
                    }
                }
            }
        }
    }

    menuFor?.let { e ->
        AlertDialog(
            onDismissRequest = { menuFor = null },
            title = { Text(e.name, maxLines = 2, overflow = TextOverflow.Ellipsis) },
            text = {
                Column {
                    if (!e.dir) MenuItem(R.drawable.ic_download, "Download to this phone") {
                        menuFor = null
                        if (folder != null) {
                            model.download(link, folder, path, e)
                            scope.launch { snack.showSnackbar("Downloading to Downloads/CloudAx") }
                        }
                    }
                    MenuItem(R.drawable.ic_edit, "Rename", enabled = canWrite) { menuFor = null; renameFor = e }
                    MenuItem(R.drawable.ic_delete, "Delete", enabled = canDelete) { menuFor = null; deleteFor = e }
                    if (!canWrite || !canDelete) Text("Some actions are off: allow them for this phone on the PC under Connected apps.",
                        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(top = 8.dp))
                }
            },
            confirmButton = { TextButton(onClick = { menuFor = null }) { Text("Close") } },
        )
    }
    renameFor?.let { e ->
        TextPrompt("Rename", e.name, "Rename", { renameFor = null }) { n -> renameFor = null; act("Renamed") { rename(screen.folderId, joinPath(path, e.name), n) } }
    }
    deleteFor?.let { e ->
        Confirm("Delete ${e.name}?", "It goes to the Recycle Bin on ${link.name}.", "Delete", { deleteFor = null }) {
            deleteFor = null; act("Moved to Recycle Bin") { delete(screen.folderId, joinPath(path, e.name)) }
        }
    }
    if (newFolder) TextPrompt("New folder", "", "Create", { newFolder = false }) { n -> newFolder = false; act("Folder created") { mkdir(screen.folderId, path, n) } }
}

@Composable
private fun MenuItem(icon: Int, label: String, enabled: Boolean = true, onClick: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().clickable(enabled = enabled, onClick = onClick).padding(vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        val c = if (enabled) MaterialTheme.colorScheme.onSurface else MaterialTheme.colorScheme.outline
        Ic(icon, c)
        Spacer(Modifier.width(14.dp))
        Text(label, color = c)
    }
}

// ================================================================ Transfers

@Composable
fun TransfersScreen(model: AppModel, bottom: @Composable () -> Unit) {
    val transfers by model.transfers.collectAsState()
    Scaffold(
        topBar = {
            TopBar("Transfers") {
                if (transfers.any { it.state != TState.Running && it.state != TState.Hashing }) TextButton(onClick = model::clearFinished) { Text("Clear") }
            }
        },
        bottomBar = bottom,
    ) { pad ->
        if (transfers.isEmpty()) {
            Box(Modifier.padding(pad).fillMaxSize().padding(24.dp), contentAlignment = Alignment.Center) {
                Text("No transfers yet. Open a shared folder to download or upload files.", color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        } else {
            LazyColumn(contentPadding = PaddingValues(16.dp, pad.calculateTopPadding(), 16.dp, pad.calculateBottomPadding() + 16.dp)) {
                items(transfers, key = { it.id }) { t -> TransferRow(t) { model.cancel(t.id) }; Spacer(Modifier.height(10.dp)) }
                item {
                    Text("Keep CloudAx open while large files transfer; Android may pause apps in the background.",
                        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(4.dp))
                }
            }
        }
    }
}

@Composable
private fun TransferRow(t: Transfer, onCancel: () -> Unit) {
    Panel {
        Column {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Ic(if (t.upload) R.drawable.ic_upload else R.drawable.ic_download, MaterialTheme.colorScheme.primary)
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    Text(t.fileName, maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.titleSmall)
                    val stateText = when (t.state) {
                        TState.Hashing -> "Checking file (SHA-256)…"
                        TState.Running -> "${bytes(t.done)} of ${bytes(t.size)}"
                        TState.Done -> t.note ?: "Done"
                        TState.Failed -> "Failed: ${t.error ?: "unknown error"}"
                        TState.Canceled -> "Canceled"
                    }
                    Text((if (t.upload) "To " else "From ") + t.deviceName + " · " + stateText, style = MaterialTheme.typography.bodySmall,
                        color = if (t.state == TState.Failed) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant)
                }
                if (t.state == TState.Running || t.state == TState.Hashing) IconButton(onClick = onCancel) { Ic(R.drawable.ic_close) }
            }
            if (t.state == TState.Running || t.state == TState.Hashing) {
                Spacer(Modifier.height(8.dp))
                if (t.state == TState.Hashing || t.size <= 0) LinearProgressIndicator(Modifier.fillMaxWidth())
                else LinearProgressIndicator(progress = { (t.done.toFloat() / t.size).coerceIn(0f, 1f) }, modifier = Modifier.fillMaxWidth())
            }
        }
    }
}

// ================================================================ About / this phone

@Composable
fun AboutScreen(model: AppModel, bottom: @Composable () -> Unit) {
    Scaffold(topBar = { TopBar("This phone") }, bottomBar = bottom) { pad ->
        Column(Modifier.padding(pad).padding(16.dp).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Panel {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(model.phoneName, style = MaterialTheme.typography.titleLarge)
                    Text("CloudAx for Android 0.1.0 · protocol v1", color = MaterialTheme.colorScheme.onSurfaceVariant)
                    Spacer(Modifier.height(4.dp))
                    Text("This phone's key fingerprint", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    Fingerprint(Identity.fingerprint)
                    Text("Your PC shows this next to the phone under Connected apps. The key lives in the Android Keystore and can't be copied off the phone.",
                        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
            }
            Panel {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("How CloudAx connects", style = MaterialTheme.typography.titleMedium)
                    Text("• Your phone talks to your PC directly over your Wi-Fi. Nothing goes through a cloud server.", style = MaterialTheme.typography.bodyMedium)
                    Text("• The connection is encrypted (TLS) and pinned to your PC's key, so a fake device can't pretend to be it.", style = MaterialTheme.typography.bodyMedium)
                    Text("• Every upload is checked with SHA-256 by the PC before it is saved.", style = MaterialTheme.typography.bodyMedium)
                    Text("• Connections from outside your home network come in a later version.", style = MaterialTheme.typography.bodyMedium)
                }
            }
        }
    }
}
