@file:OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)

package com.axaption.cloudax.ui

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.Button
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilterChip
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.axaption.cloudax.AppModel
import com.axaption.cloudax.R
import com.axaption.cloudax.core.Identity
import com.axaption.cloudax.share.PhoneClient
import kotlinx.coroutines.delay

@Composable
fun ShareScreen(model: AppModel, bottom: @Composable () -> Unit) {
    val s by model.share.state.collectAsState()
    val log by model.shareLog.collectAsState()
    var revoke by remember { mutableStateOf<PhoneClient?>(null) }
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }
    LaunchedEffect(s.code) {
        while (s.code != null) {
            now = System.currentTimeMillis()
            if (now > (s.code?.expiresAt ?: 0)) model.cancelPairingCode()
            delay(1000)
        }
    }
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri -> if (uri != null) model.addSharedDir(uri) }

    Scaffold(topBar = { TopBar("Share from this phone", "Let your PC open folders on this phone") }, bottomBar = bottom) { pad ->
        LazyColumn(contentPadding = PaddingValues(16.dp, pad.calculateTopPadding(), 16.dp, pad.calculateBottomPadding() + 24.dp)) {
            item {
                Panel {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text("Share folders", style = MaterialTheme.typography.titleMedium)
                            val ip = model.phoneIp()
                            Text(
                                when {
                                    !s.enabled -> "Off. Paired PCs can't open anything on this phone."
                                    s.serverError != null -> "Couldn't start: ${s.serverError}"
                                    s.serverPort > 0 -> "On · ${ip ?: "this phone"}:${s.serverPort} · while CloudAx is open"
                                    else -> "Starting…"
                                },
                                style = MaterialTheme.typography.bodySmall,
                                color = if (s.enabled && s.serverPort > 0) Ok else if (s.serverError != null) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                        }
                        Switch(checked = s.enabled, onCheckedChange = { model.setSharing(it) })
                    }
                }
            }

            item { Section("Shared folders") }
            if (s.dirs.isEmpty()) item {
                Text("Nothing shared yet. Only folders you add here can be opened by your PC — never the whole phone.",
                    style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding4())
            }
            items(s.dirs, key = { it.id }) { d ->
                Panel {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Ic(R.drawable.ic_folder, MaterialTheme.colorScheme.primary)
                        Spacer(Modifier.width(12.dp))
                        Column(Modifier.weight(1f)) {
                            Text(d.name, style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(if (d.readOnly) "Read-only" else "PC can add and change files (if allowed below)",
                                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                        }
                        TextButton(onClick = { model.toggleReadOnly(d.id) }) { Text(if (d.readOnly) "Allow edits" else "Make read-only") }
                        IconButton(onClick = { model.removeSharedDir(d.id) }) { Ic(R.drawable.ic_close) }
                    }
                }
                Spacer(Modifier.height(10.dp))
            }
            item {
                OutlinedButton(onClick = { picker.launch(null) }, modifier = Modifier.fillMaxWidth()) {
                    Ic(R.drawable.ic_add, MaterialTheme.colorScheme.primary, 18); Spacer(Modifier.width(8.dp)); Text("Add folder")
                }
            }

            item { Section("Pair a PC with this phone") }
            item {
                Panel {
                    Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        val code = s.code
                        if (code == null) {
                            Text("On the PC open CloudAx → Phones & devices → Pair, then enter the code you create here.",
                                style = MaterialTheme.typography.bodyMedium, textAlign = TextAlign.Center)
                            Button(onClick = { model.newPairingCode() }, enabled = s.enabled && s.serverPort > 0) { Text("Create pairing code") }
                            if (!s.enabled) Text("Turn on “Share folders” first.", style = MaterialTheme.typography.bodySmall, color = Warn)
                        } else {
                            Text("Pairing code", style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)
                            Text(code.code.take(4) + "-" + code.code.drop(4), fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, fontSize = 38.sp)
                            val left = ((code.expiresAt - now) / 1000).coerceAtLeast(0)
                            Text("Expires in ${left / 60}:${"%02d".format(left % 60)} · single use", style = MaterialTheme.typography.bodySmall,
                                color = if (left < 60) Warn else MaterialTheme.colorScheme.onSurfaceVariant)
                            TextButton(onClick = { model.cancelPairingCode() }) { Text("Cancel") }
                        }
                        Text("This phone's key", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                        Fingerprint(Identity.fingerprint)
                        Text("The PC shows this key before pairing. Make sure they match.", style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center)
                    }
                }
            }

            item { Section("PCs that can open this phone") }
            if (s.clients.isEmpty()) item {
                Text("None yet.", style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding4())
            }
            items(s.clients, key = { it.id }) { c ->
                Panel {
                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Ic(R.drawable.ic_computer, MaterialTheme.colorScheme.primary)
                            Spacer(Modifier.width(12.dp))
                            Column(Modifier.weight(1f)) {
                                Text(c.name, style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                Text("Paired ${ago(c.pairedAt)} · last active ${ago(c.lastSeen)}", style = MaterialTheme.typography.bodySmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant)
                            }
                            TextButton(onClick = { revoke = c }) { Text("Revoke", color = MaterialTheme.colorScheme.error) }
                        }
                        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            listOf("files.read" to "Browse & download", "files.write" to "Upload & edit", "files.delete" to "Delete").forEach { (k, label) ->
                                val on = k in c.permissions
                                FilterChip(selected = on, onClick = { model.setClientPermission(c.id, k, !on) }, label = { Text(label) })
                            }
                        }
                    }
                }
                Spacer(Modifier.height(10.dp))
            }
            item {
                Spacer(Modifier.height(8.dp))
                Note("Files deleted by a PC are removed from the phone permanently (Android has no recycle bin for them). Sharing stops when you leave CloudAx.", Warn)
            }
            if (log.isNotEmpty()) {
                item { Section("Activity") }
                items(log) { line -> Text(line, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding4()) }
            }
        }
    }
    revoke?.let { c ->
        Confirm("Revoke ${c.name}?", "It loses access to this phone immediately and must be paired again.", "Revoke", { revoke = null }) {
            model.revokeClient(c.id); revoke = null
        }
    }
}

private fun Modifier.padding4() = this.padding(4.dp)
