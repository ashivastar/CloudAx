package com.axaption.cloudax

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.compose.material3.Icon
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.res.painterResource
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import com.axaption.cloudax.ui.AboutScreen
import com.axaption.cloudax.ui.CloudAxTheme
import com.axaption.cloudax.ui.DeviceScreen
import com.axaption.cloudax.ui.FilesScreen
import com.axaption.cloudax.ui.HomeScreen
import com.axaption.cloudax.ui.PairScreen
import com.axaption.cloudax.ui.ShareScreen
import com.axaption.cloudax.ui.TransfersScreen

/** Screens. Encoded as strings so the back stack survives rotation. */
sealed interface Screen {
    data object Home : Screen
    data object Transfers : Screen
    data object About : Screen
    data object Share : Screen
    data class Pair(val peerId: String? = null) : Screen
    data class Device(val id: String) : Screen
    data class Files(val deviceId: String, val folderId: String, val path: String) : Screen

    fun encode(): String = when (this) {
        Home -> "home"
        Transfers -> "transfers"
        About -> "about"
        Share -> "share"
        is Pair -> "pair|${peerId ?: ""}"
        is Device -> "device|$id"
        is Files -> "files|$deviceId|$folderId|$path"
    }

    companion object {
        fun decode(s: String): Screen {
            val p = s.split("|", limit = 4)
            return when (p[0]) {
                "transfers" -> Transfers
                "about" -> About
                "share" -> Share
                "pair" -> Pair(p.getOrNull(1)?.ifBlank { null })
                "device" -> Device(p[1])
                "files" -> Files(p[1], p[2], p[3])
                else -> Home
            }
        }
    }
}

class MainActivity : ComponentActivity() {
    private val model: AppModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        lifecycle.addObserver(object : DefaultLifecycleObserver {
            override fun onStart(owner: LifecycleOwner) = model.onForeground(true)
            override fun onStop(owner: LifecycleOwner) = model.onForeground(false)
        })
        setContent { CloudAxTheme { CloudAxApp(model) } }
    }
}

@Composable
private fun CloudAxApp(model: AppModel) {
    var stackEnc by rememberSaveable { mutableStateOf(listOf("home")) }
    val stack = stackEnc.map { Screen.decode(it) }
    val screen = stack.last()
    val nav = Nav(
        push = { s -> stackEnc = stackEnc + s.encode() },
        back = { if (stackEnc.size > 1) stackEnc = stackEnc.dropLast(1) },
        root = { s -> stackEnc = listOf(s.encode()) },
        replace = { s -> stackEnc = stackEnc.dropLast(1) + s.encode() },
    )
    BackHandler(enabled = stack.size > 1) { nav.back() }

    val transfers by model.transfers.collectAsState()
    val active = transfers.count { it.state == TState.Running || it.state == TState.Hashing }
    val bottom: @Composable () -> Unit = {
        NavigationBar {
            NavigationBarItem(screen == Screen.Home, { nav.root(Screen.Home) },
                icon = { Icon(painterResource(R.drawable.ic_computer), null) }, label = { Text("Devices") })
            NavigationBarItem(screen == Screen.Share, { nav.root(Screen.Share) },
                icon = { Icon(painterResource(R.drawable.ic_folder), null) }, label = { Text("Share") })
            NavigationBarItem(screen == Screen.Transfers, { nav.root(Screen.Transfers) },
                icon = { Icon(painterResource(R.drawable.ic_swap), null) }, label = { Text(if (active > 0) "Transfers ($active)" else "Transfers") })
            NavigationBarItem(screen == Screen.About, { nav.root(Screen.About) },
                icon = { Icon(painterResource(R.drawable.ic_shield), null) }, label = { Text("This phone") })
        }
    }

    when (screen) {
        Screen.Home -> HomeScreen(model, nav, bottom)
        Screen.Transfers -> TransfersScreen(model, bottom)
        Screen.About -> AboutScreen(model, bottom)
        Screen.Share -> ShareScreen(model, bottom)
        is Screen.Pair -> PairScreen(model, nav, screen.peerId)
        is Screen.Device -> DeviceScreen(model, nav, screen.id)
        is Screen.Files -> FilesScreen(model, nav, screen)
    }
}

class Nav(
    val push: (Screen) -> Unit,
    val back: () -> Unit,
    val root: (Screen) -> Unit,
    val replace: (Screen) -> Unit,
)
