package com.axaption.cloudax

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.remember
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import com.axaption.cloudax.ui.AboutScreen
import com.axaption.cloudax.ui.CloudAxTheme
import com.axaption.cloudax.ui.DeviceScreen
import com.axaption.cloudax.ui.FilesScreen
import com.axaption.cloudax.ui.HomeScreen
import com.axaption.cloudax.ui.PairScreen
import com.axaption.cloudax.ui.PairSheet
import com.axaption.cloudax.ui.PillBar
import com.axaption.cloudax.ui.PillItem
import com.axaption.cloudax.ui.ShareScreen
import com.axaption.cloudax.ui.TransfersScreen

/** Screens. Encoded as strings so the back stack survives rotation. */
sealed interface Screen {
    data object Home : Screen
    data object Transfers : Screen
    data object About : Screen
    data object Share : Screen
    /** tab: 0 receive, 1 send */
    data class Pair(val tab: Int = 0) : Screen
    data class Device(val id: String) : Screen
    data class Files(val deviceId: String, val folderId: String, val path: String) : Screen

    fun encode(): String = when (this) {
        Home -> "home"
        Transfers -> "transfers"
        About -> "about"
        Share -> "share"
        is Pair -> "pair|$tab"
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
                "pair" -> Pair(p.getOrNull(1)?.toIntOrNull() ?: 0)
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
    val share by model.share.state.collectAsState()
    val active = transfers.count { it.state == TState.Running || it.state == TState.Hashing }
    val pending = share.requests.count { it.state == 0 && it.expiresAt > System.currentTimeMillis() }
    var sheet by remember { mutableStateOf(false) }
    val items = listOf(
        PillItem("home", R.drawable.ic_computer, "Devices"),
        PillItem("share", R.drawable.ic_folder, "Share"),
        PillItem("transfers", R.drawable.ic_swap, "Transfers", active),
        PillItem("about", R.drawable.ic_shield, "Phone"),
    )
    val bottom: @Composable () -> Unit = {
        PillBar(items, screen.encode().substringBefore('|'), { k -> nav.root(Screen.decode(k)) }, pending, sheet) { sheet = true }
    }

    AnimatedContent(
        targetState = stackEnc,
        transitionSpec = {
            val forward = targetState.size > initialState.size
            val tabSwitch = targetState.size == 1 && initialState.size == 1
            when {
                tabSwitch -> fadeIn(tween(180)) togetherWith fadeOut(tween(120))
                forward -> (slideInHorizontally(tween(260)) { it / 4 } + fadeIn(tween(220))) togetherWith (slideOutHorizontally(tween(260)) { -it / 8 } + fadeOut(tween(160)))
                else -> (slideInHorizontally(tween(260)) { -it / 8 } + fadeIn(tween(220))) togetherWith (slideOutHorizontally(tween(260)) { it / 4 } + fadeOut(tween(160)))
            }
        },
        contentKey = { it.joinToString("/") },
        label = "screens",
    ) { st ->
        when (val sc = Screen.decode(st.last())) {
            Screen.Home -> HomeScreen(model, nav, bottom)
            Screen.Transfers -> TransfersScreen(model, bottom)
            Screen.About -> AboutScreen(model, bottom)
            Screen.Share -> ShareScreen(model, bottom) { nav.push(Screen.Pair(0)) }
            is Screen.Pair -> PairScreen(model, nav, sc.tab)
            is Screen.Device -> DeviceScreen(model, nav, sc.id)
            is Screen.Files -> FilesScreen(model, nav, sc)
        }
    }
    if (sheet) PairSheet(pending, { sheet = false }) { t -> sheet = false; nav.push(Screen.Pair(t)) }
}

class Nav(
    val push: (Screen) -> Unit,
    val back: () -> Unit,
    val root: (Screen) -> Unit,
    val replace: (Screen) -> Unit,
)
