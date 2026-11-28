package com.axaption.cloudax.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

val Ok = Color(0xFF22C55E)
val Warn = Color(0xFFF59E0B)
val Bad = Color(0xFFEF4444)

private val Dark = darkColorScheme(
    primary = Color(0xFF60A5FA),
    onPrimary = Color(0xFF0B1220),
    primaryContainer = Color(0xFF1E3A5F),
    onPrimaryContainer = Color(0xFFD6E6FF),
    secondary = Color(0xFF22D3EE),
    secondaryContainer = Color(0xFF1E3A5F),
    onSecondaryContainer = Color(0xFFD6E6FF),
    background = Color(0xFF0B0F17),
    onBackground = Color(0xFFE6EBF3),
    surface = Color(0xFF0F1520),
    onSurface = Color(0xFFE6EBF3),
    surfaceVariant = Color(0xFF182133),
    onSurfaceVariant = Color(0xFFA3AEC2),
    surfaceContainer = Color(0xFF131A27),
    surfaceContainerHigh = Color(0xFF182133),
    surfaceContainerLow = Color(0xFF111724),
    outline = Color(0xFF2D3A52),
    outlineVariant = Color(0xFF222C3F),
    error = Bad,
)

private val Light = lightColorScheme(
    primary = Color(0xFF2563EB),
    onPrimary = Color.White,
    primaryContainer = Color(0xFFDBE7FF),
    onPrimaryContainer = Color(0xFF0B2A66),
    secondary = Color(0xFF0891B2),
    secondaryContainer = Color(0xFFDBE7FF),
    onSecondaryContainer = Color(0xFF0B2A66),
    background = Color(0xFFF5F7FB),
    surface = Color(0xFFF5F7FB),
    surfaceVariant = Color(0xFFEEF1F7),
    onSurfaceVariant = Color(0xFF4A5568),
    surfaceContainer = Color.White,
    surfaceContainerHigh = Color(0xFFF3F5FA),
    surfaceContainerLow = Color(0xFFFAFBFD),
    outline = Color(0xFFCFD7E5),
    outlineVariant = Color(0xFFE2E7F0),
    error = Color(0xFFDC2626),
)

@Composable
fun CloudAxTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = if (isSystemInDarkTheme()) Dark else Light, content = content)
}
