package com.axaption.cloudax.ui

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.expandHorizontally
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkHorizontally
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.axaption.cloudax.R

/** Springy "press down" feedback for anything clickable. */
@Composable
fun Modifier.pressScale(source: MutableInteractionSource, pressed: Float = 0.95f): Modifier {
    val isPressed by source.collectIsPressedAsState()
    val s by animateFloatAsState(if (isPressed) pressed else 1f, spring(dampingRatio = Spring.DampingRatioMediumBouncy, stiffness = Spring.StiffnessMedium), label = "press")
    return this.graphicsLayer { scaleX = s; scaleY = s }
}

class PillItem(val key: String, val icon: Int, val label: String, val badge: Int = 0)

/**
 * Floating pill-shaped bottom bar with a round + button in the middle.
 * The selected item grows into a tinted pill with its label.
 */
@Composable
fun PillBar(items: List<PillItem>, selected: String?, onSelect: (String) -> Unit, plusBadge: Int, plusOpen: Boolean, onPlus: () -> Unit) {
    Box(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 16.dp, vertical = 10.dp), contentAlignment = Alignment.Center) {
        Surface(
            shape = RoundedCornerShape(50),
            color = MaterialTheme.colorScheme.surfaceContainerHigh,
            tonalElevation = 3.dp,
            shadowElevation = 12.dp,
        ) {
            Row(Modifier.height(66.dp).padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(2.dp)) {
                val half = items.size / 2
                items.take(half).forEach { PillButton(it, it.key == selected) { onSelect(it.key) } }
                PlusButton(plusBadge, plusOpen, onPlus)
                items.drop(half).forEach { PillButton(it, it.key == selected) { onSelect(it.key) } }
            }
        }
    }
}

@Composable
private fun PillButton(item: PillItem, on: Boolean, onClick: () -> Unit) {
    val source = remember { MutableInteractionSource() }
    val bg by animateColorAsState(if (on) MaterialTheme.colorScheme.primaryContainer else Color.Transparent, label = "pillBg")
    val fg by animateColorAsState(if (on) MaterialTheme.colorScheme.onPrimaryContainer else MaterialTheme.colorScheme.onSurfaceVariant, label = "pillFg")
    Row(
        Modifier.pressScale(source, 0.9f).height(48.dp).background(bg, RoundedCornerShape(50))
            .clickable(interactionSource = source, indication = androidx.compose.material3.ripple(bounded = false)) { onClick() }
            .padding(horizontal = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box {
            Ic(item.icon, fg, 22)
            if (item.badge > 0) Badge(item.badge, Modifier.align(Alignment.TopEnd).offset(x = 8.dp, y = (-6).dp))
        }
        AnimatedVisibility(on, enter = expandHorizontally() + fadeIn(), exit = shrinkHorizontally() + fadeOut()) {
            Row {
                Spacer(Modifier.width(8.dp))
                Text(item.label, color = fg, fontWeight = FontWeight.SemiBold, fontSize = 14.sp, maxLines = 1)
            }
        }
    }
}

@Composable
private fun PlusButton(badge: Int, open: Boolean, onClick: () -> Unit) {
    val source = remember { MutableInteractionSource() }
    val rot by animateFloatAsState(if (open) 45f else 0f, spring(dampingRatio = Spring.DampingRatioMediumBouncy), label = "plusRot")
    Box(Modifier.padding(horizontal = 6.dp)) {
        Box(
            Modifier.pressScale(source, 0.86f).size(54.dp).background(MaterialTheme.colorScheme.primary, CircleShape)
                .clickable(interactionSource = source, indication = androidx.compose.material3.ripple(bounded = true)) { onClick() },
            contentAlignment = Alignment.Center,
        ) {
            Box(Modifier.graphicsLayer { rotationZ = rot }) { Ic(R.drawable.ic_add, MaterialTheme.colorScheme.onPrimary, 28) }
        }
        if (badge > 0) Badge(badge, Modifier.align(Alignment.TopEnd))
    }
}

@Composable
fun Badge(n: Int, modifier: Modifier = Modifier) {
    Box(modifier.size(18.dp).background(MaterialTheme.colorScheme.error, CircleShape), contentAlignment = Alignment.Center) {
        Text(if (n > 9) "9+" else n.toString(), color = Color.White, fontSize = 10.sp, fontWeight = FontWeight.Bold)
    }
}
