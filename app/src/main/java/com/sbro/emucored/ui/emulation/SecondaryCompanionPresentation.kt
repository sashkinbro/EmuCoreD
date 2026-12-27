// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.ui.emulation

import android.util.DisplayMetrics
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.Density
import com.sbro.emucored.core.InterfaceScale
import android.app.Activity
import android.app.Presentation
import android.os.Bundle
import android.util.Log
import android.view.Display
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.WindowManager
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ExitToApp
import androidx.compose.material.icons.automirrored.rounded.VolumeOff
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.Menu
import androidx.compose.material.icons.rounded.OndemandVideo
import androidx.compose.material.icons.rounded.Pause
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Remove
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.SwapVert
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import com.sbro.emucored.ui.theme.style.IconButton
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Text
import androidx.compose.material3.Typography
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.ViewCompositionStrategy
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.LifecycleRegistry
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.savedstate.SavedStateRegistry
import androidx.savedstate.SavedStateRegistryController
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import com.sbro.emucored.R
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.GamePlatform
import com.sbro.emucored.ui.common.GameCoverArt
import com.sbro.emucored.ui.common.GameCoverAspectRatio
import com.sbro.emucored.ui.common.gameCoverAspectRatio
import com.sbro.emucored.ui.common.gameCoverContentScale
import com.sbro.emucored.ui.common.gameCoverShape
import com.sbro.emucored.ui.settings.consolePlatformLabel
import com.sbro.emucored.ui.theme.LocalThemeExtras
import com.sbro.emucored.ui.theme.ThemeExtras
import com.sbro.emucored.ui.theme.neon.LocalNeonTheme
import com.sbro.emucored.ui.theme.neon.NeonCrtOverlay
import com.sbro.emucored.ui.theme.neon.neonShape
import com.sbro.emucored.ui.theme.style.Button
import com.sbro.emucored.ui.theme.style.OutlinedButton
import com.sbro.emucored.ui.theme.style.Surface
import kotlin.math.roundToInt
import kotlinx.coroutines.flow.MutableStateFlow

private const val TAG = "CompanionPresentation"

internal data class CompanionDisplaySnapshot(
    val mode: Int,
    val showPerformance: Boolean,
    val gameTitle: String,
    val gameCoverPath: String?,
    val platform: GamePlatform,
    val isPaused: Boolean,
    val showMenu: Boolean,
    val controlsVisible: Boolean,
    val audioMuted: Boolean,
    val frameLimitEnabled: Boolean,
    val currentSlot: Int,
    val activePlayTimeMs: Long,
    val fps: String,
    val speedPercent: Float,
    val overlayText: String,
    val isActionInProgress: Boolean,
    val touchpadSensitivity: Int = AppPreferences.COMPANION_TOUCHPAD_DEFAULT,
    val dimAfterSeconds: Int = 0,
    val currentSlotLastModified: Long = 0L
)

/** The interactive parts of the second display that live in the game screen's composition. */
internal class CompanionPanels(
    val input: CompanionInput?,
    /** The touch gamepad, drawn on the second display; null when the console cannot use it there. */
    val gamepad: (@Composable () -> Unit)?
)

internal data class CompanionDisplayActions(
    val onPauseToggle: () -> Unit,
    val onQuickSave: () -> Unit,
    val onQuickLoad: () -> Unit,
    val onPrevSlot: () -> Unit,
    val onNextSlot: () -> Unit,
    val onToggleMenu: () -> Unit,
    val onToggleControls: () -> Unit,
    /** Null for a console whose sound the app does not mute itself. */
    val onToggleAudioMute: (() -> Unit)?,
    val onToggleFrameLimit: () -> Unit,
    val onExit: () -> Unit,
    val onSelectMode: (Int) -> Unit = {},
    /** Moves the game to the second display and back; null when it cannot. */
    val onSwapScreens: (() -> Unit)? = null,
    val gameOnSecondDisplay: Boolean = false
)

internal data class CompanionThemeSnapshot(
    val colorScheme: ColorScheme,
    val typography: Typography,
    val shapes: Shapes,
    val neonTheme: Boolean,
    val themeExtras: ThemeExtras
)

/**
 * Secondary-display [Presentation] hosting an interactive Compose companion view
 * (dashboard or session info/telemetry) while playing single-screen consoles.
 *
 * Uses [WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE] so hardware gamepads and
 * keyboards continue routing straight to the primary gameplay window.
 */
internal class SecondaryCompanionPresentation(
    private val hostActivity: Activity,
    display: Display,
    initialSnapshot: CompanionDisplaySnapshot,
    initialActions: CompanionDisplayActions,
    initialTheme: CompanionThemeSnapshot,
    initialPanels: CompanionPanels,
    private val onDisplayGone: () -> Unit
) : Presentation(hostActivity, display), LifecycleOwner, SavedStateRegistryOwner {

    private val lifecycleRegistry = LifecycleRegistry(this)
    private val savedStateController = SavedStateRegistryController.create(this)

    private var snapshotState by mutableStateOf(initialSnapshot)
    private var actionsState by mutableStateOf(initialActions)
    private var themeState by mutableStateOf(initialTheme)
    private var panelsState by mutableStateOf(initialPanels)

    override val lifecycle: Lifecycle
        get() = lifecycleRegistry

    override val savedStateRegistry: SavedStateRegistry
        get() = savedStateController.savedStateRegistry

    override fun onCreate(savedInstanceState: Bundle?) {
        savedStateController.performAttach()
        savedStateController.performRestore(savedInstanceState)
        super.onCreate(savedInstanceState)
        setCancelable(false)
        setCanceledOnTouchOutside(false)

        window?.let { win ->
            win.addFlags(
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
                    WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
            )
            win.decorView.setViewTreeLifecycleOwner(this)
            win.decorView.setViewTreeSavedStateRegistryOwner(this)
            WindowCompat.setDecorFitsSystemWindows(win, false)
            WindowInsetsControllerCompat(win, win.decorView).apply {
                hide(WindowInsetsCompat.Type.systemBars())
                systemBarsBehavior =
                    WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        }

        val composeView = ComposeView(context).apply {
            setViewCompositionStrategy(ViewCompositionStrategy.DisposeOnDetachedFromWindow)
            setContent {
                ScaledForDisplay(display) {
                    val theme = themeState
                    MaterialTheme(
                        colorScheme = theme.colorScheme,
                        typography = theme.typography,
                        shapes = theme.shapes
                    ) {
                        CompositionLocalProvider(
                            LocalThemeExtras provides theme.themeExtras,
                            LocalNeonTheme provides theme.neonTheme,
                            LocalContentColor provides theme.colorScheme.onSurface
                        ) {
                            Box(
                                modifier = Modifier
                                    .fillMaxSize()
                                    .background(MaterialTheme.colorScheme.background)
                            ) {
                                CompanionScreen(
                                    snapshot = snapshotState,
                                    actions = actionsState,
                                    panels = panelsState
                                )
                                if (theme.neonTheme) {
                                    NeonCrtOverlay()
                                }
                            }
                        }
                    }
                }
            }
        }

        setContentView(composeView)
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_CREATE)
    }

    override fun onStart() {
        super.onStart()
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_START)
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_RESUME)
    }

    override fun onStop() {
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_PAUSE)
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_STOP)
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_DESTROY)
        super.onStop()
    }

    fun update(
        snapshot: CompanionDisplaySnapshot,
        actions: CompanionDisplayActions,
        theme: CompanionThemeSnapshot,
        panels: CompanionPanels
    ) {
        snapshotState = snapshot
        actionsState = actions
        themeState = theme
        panelsState = panels
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        hostActivity.dispatchKeyEvent(event)

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean =
        hostActivity.dispatchGenericMotionEvent(event)

    override fun onDisplayRemoved() {
        onDisplayGone()
        super.onDisplayRemoved()
    }
}

@Composable
internal fun CompanionSecondaryDisplayHost(
    display: Display,
    viewModel: EmulationViewModel,
    uiState: EmulationUiState,
    mode: Int,
    showPerformance: Boolean,
    actions: CompanionDisplayActions,
    onPresentationFailed: () -> Unit,
    touchpadSensitivity: Int = AppPreferences.COMPANION_TOUCHPAD_DEFAULT,
    dimAfterSeconds: Int = 0,
    panels: CompanionPanels = CompanionPanels(null, null),
    /** Called with true while the second display shows the touch gamepad, so the main overlay can step aside. */
    onGamepadShown: (Boolean) -> Unit = {}
) {
    val context = LocalContext.current
    val hostActivity = remember(context) { context.findHostActivity() }
    val lifecycleOwner = LocalLifecycleOwner.current
    val currentFailureCallback by rememberUpdatedState(onPresentationFailed)

    val shownMode = effectiveCompanionMode(mode, panels.input, panels.gamepad != null)
    val performanceRequested = showPerformance || shownMode == AppPreferences.COMPANION_DISPLAY_MODE_MONITOR
    // Follows only what this mode shows: anything else would redraw the whole second display for nothing.
    val performance by remember(viewModel, performanceRequested) {
        if (performanceRequested) viewModel.performanceState else MutableStateFlow(EmulationPerformanceState())
    }.collectAsState()
    DisposableEffect(viewModel, performanceRequested) {
        viewModel.setCompanionPerformanceRequested(performanceRequested)
        onDispose {
            viewModel.setCompanionPerformanceRequested(false)
        }
    }
    val currentGamepadShown by rememberUpdatedState(onGamepadShown)
    val gamepadShown = shownMode == AppPreferences.COMPANION_DISPLAY_MODE_GAMEPAD
    DisposableEffect(gamepadShown) {
        currentGamepadShown(gamepadShown)
        onDispose { currentGamepadShown(false) }
    }

    val activePlayTimeMs by remember(viewModel, gamepadShown) {
        if (gamepadShown) MutableStateFlow(0L) else viewModel.activePlayTimeMs
    }.collectAsState()
    val snapshot = CompanionDisplaySnapshot(
        mode = AppPreferences.normalizeCompanionDisplayMode(mode),
        showPerformance = showPerformance,
        gameTitle = uiState.currentGameTitle.ifBlank { uiState.currentGameSubtitle },
        gameCoverPath = uiState.currentGameCoverPath,
        platform = uiState.gamePlatform,
        isPaused = uiState.isPaused,
        showMenu = uiState.showMenu,
        controlsVisible = uiState.controlsVisible,
        audioMuted = uiState.audioMuted,
        frameLimitEnabled = uiState.frameLimitEnabled,
        currentSlot = uiState.currentSlot,
        activePlayTimeMs = activePlayTimeMs,
        fps = performance.fps,
        speedPercent = performance.speedPercent,
        overlayText = performance.overlayText,
        isActionInProgress = uiState.isActionInProgress,
        touchpadSensitivity = touchpadSensitivity,
        dimAfterSeconds = dimAfterSeconds,
        currentSlotLastModified = uiState.currentSlotLastModified
    )
    val themeSnapshot = CompanionThemeSnapshot(
        colorScheme = MaterialTheme.colorScheme,
        typography = MaterialTheme.typography,
        shapes = MaterialTheme.shapes,
        neonTheme = LocalNeonTheme.current,
        themeExtras = LocalThemeExtras.current
    )

    val latestSnapshot by rememberUpdatedState(snapshot)
    val latestActions by rememberUpdatedState(actions)
    val latestTheme by rememberUpdatedState(themeSnapshot)
    val latestPanels by rememberUpdatedState(panels)

    var presentation by remember(hostActivity, display.displayId) {
        mutableStateOf<SecondaryCompanionPresentation?>(null)
    }

    SideEffect {
        presentation?.update(snapshot, actions, themeSnapshot, panels)
    }

    DisposableEffect(hostActivity, display, lifecycleOwner) {
        if (hostActivity == null || !display.isValid) {
            currentFailureCallback()
            return@DisposableEffect onDispose { }
        }

        var activePresentation: SecondaryCompanionPresentation? = null

        fun showPresentation() {
            if (activePresentation != null || !display.isValid || hostActivity.isFinishing) return
            val created = SecondaryCompanionPresentation(
                hostActivity = hostActivity,
                display = display,
                initialSnapshot = latestSnapshot,
                initialActions = latestActions,
                initialTheme = latestTheme,
                initialPanels = latestPanels,
                onDisplayGone = {
                    activePresentation = null
                    presentation = null
                }
            )
            runCatching {
                created.show()
                activePresentation = created
                presentation = created
            }.onFailure { error ->
                Log.w(TAG, "Failed to show SecondaryCompanionPresentation on display ${display.displayId}", error)
                val _ = runCatching { created.dismiss() }
                activePresentation = null
                presentation = null
                currentFailureCallback()
            }
        }

        fun dismissPresentation() {
            val current = activePresentation ?: return
            activePresentation = null
            presentation = null
            val _ = runCatching { current.dismiss() }
        }

        if (lifecycleOwner.lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED)) {
            showPresentation()
        }

        val observer = LifecycleEventObserver { _, event ->
            when (event) {
                Lifecycle.Event.ON_START -> showPresentation()
                Lifecycle.Event.ON_STOP -> dismissPresentation()
                else -> Unit
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)

        onDispose {
            lifecycleOwner.lifecycle.removeObserver(observer)
            dismissPresentation()
        }
    }
}

/** The second display: mode tabs on top, the picked panel below, dimmed after a while without a touch. */
@Composable
private fun CompanionScreen(
    snapshot: CompanionDisplaySnapshot,
    actions: CompanionDisplayActions,
    panels: CompanionPanels
) {
    val input = panels.input
    val mode = effectiveCompanionMode(snapshot.mode, input, panels.gamepad != null)
    if (input != null) {
        DisposableEffect(mode, input) {
            onDispose { if (mode == AppPreferences.COMPANION_DISPLAY_MODE_TOUCHPAD) releaseCompanionInput(input) }
        }
    }
    CompanionDimmer(snapshot.dimAfterSeconds) {
        Column(Modifier.fillMaxSize()) {
            CompanionModeTabs(
                tabs = companionTabs(input, panels.gamepad != null),
                current = mode,
                onSelect = actions.onSelectMode,
                modifier = Modifier.fillMaxWidth().padding(top = 10.dp, bottom = 2.dp)
            )
            Box(Modifier.weight(1f).fillMaxWidth()) {
                when (mode) {
                    AppPreferences.COMPANION_DISPLAY_MODE_GAMEPAD -> panels.gamepad?.invoke()
                    AppPreferences.COMPANION_DISPLAY_MODE_TOUCHPAD -> CompanionTouchpad(input!!, snapshot.touchpadSensitivity)
                    AppPreferences.COMPANION_DISPLAY_MODE_SAVES -> CompanionSaves(input!!, snapshot.currentSlot, snapshot.isActionInProgress)
                    AppPreferences.COMPANION_DISPLAY_MODE_MONITOR -> CompanionMonitor(snapshot)
                    AppPreferences.COMPANION_DISPLAY_MODE_AMBIENT -> CompanionAmbient(snapshot)
                    else -> CompanionDisplayContent(snapshot.copy(mode = mode), actions)
                }
            }
        }
    }
}

@Composable
private fun CompanionDisplayContent(
    snapshot: CompanionDisplaySnapshot,
    actions: CompanionDisplayActions
) {
    val platformLabel = consolePlatformLabel(snapshot.platform.console)
    val statusLabel = stringResource(
        if (snapshot.isPaused) R.string.companion_status_paused else R.string.companion_status_running
    )
    val formattedPlayTime = formatPlayTime(snapshot.activePlayTimeMs)
    val speedLabel = "${snapshot.speedPercent.roundToInt().coerceAtLeast(0)}%"
    val showSummaryPerformance = snapshot.showPerformance &&
        snapshot.mode != AppPreferences.COMPANION_DISPLAY_MODE_INFO

    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .padding(20.dp)
    ) {
        val isWide = maxWidth >= 560.dp && maxHeight >= 320.dp
        if (isWide) {
            Row(
                modifier = Modifier.fillMaxSize(),
                horizontalArrangement = Arrangement.spacedBy(18.dp)
            ) {
                CompanionSessionSummaryCard(
                    snapshot = snapshot,
                    platformLabel = platformLabel,
                    statusLabel = statusLabel,
                    playTimeText = formattedPlayTime,
                    speedLabel = speedLabel,
                    showPerformanceRow = showSummaryPerformance,
                    compactHeader = false,
                    modifier = Modifier
                        .weight(0.42f)
                        .fillMaxHeight()
                )
                Column(
                    modifier = Modifier
                        .weight(0.58f)
                        .fillMaxHeight()
                        .verticalScroll(rememberScrollState()),
                    verticalArrangement = Arrangement.spacedBy(14.dp)
                ) {
                    if (snapshot.mode == AppPreferences.COMPANION_DISPLAY_MODE_INFO) {
                        CompanionTelemetryDetailCard(
                            snapshot = snapshot,
                            statusLabel = statusLabel,
                            speedLabel = speedLabel,
                            modifier = Modifier.fillMaxWidth()
                        )
                    } else {
                        CompanionSaveSlotCard(
                            snapshot = snapshot,
                            actions = actions
                        )
                        CompanionQuickActionsGrid(
                            snapshot = snapshot,
                            actions = actions,
                            columns = 3
                        )
                    }
                }
            }
        } else {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                CompanionSessionSummaryCard(
                    snapshot = snapshot,
                    platformLabel = platformLabel,
                    statusLabel = statusLabel,
                    playTimeText = formattedPlayTime,
                    speedLabel = speedLabel,
                    showPerformanceRow = showSummaryPerformance,
                    compactHeader = true,
                    modifier = Modifier.fillMaxWidth()
                )
                if (snapshot.mode == AppPreferences.COMPANION_DISPLAY_MODE_INFO) {
                    CompanionTelemetryDetailCard(
                        snapshot = snapshot,
                        statusLabel = statusLabel,
                        speedLabel = speedLabel,
                        modifier = Modifier.fillMaxWidth()
                    )
                } else {
                    CompanionSaveSlotCard(
                        snapshot = snapshot,
                        actions = actions
                    )
                    CompanionQuickActionsGrid(
                        snapshot = snapshot,
                        actions = actions,
                        columns = 2
                    )
                }
            }
        }
    }
}

@Composable
private fun CompanionCardContainer(
    modifier: Modifier = Modifier,
    accentHighlight: Boolean = false,
    content: @Composable ColumnScope.() -> Unit
) {
    Surface(
        modifier = modifier,
        shape = neonShape(20.dp),
        color = if (accentHighlight) {
            MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.24f)
        } else {
            MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.28f)
        },
        border = BorderStroke(
            1.dp,
            if (accentHighlight) {
                MaterialTheme.colorScheme.primary.copy(alpha = 0.35f)
            } else {
                MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f)
            }
        )
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
            content = content
        )
    }
}

@Composable
private fun CompanionSessionSummaryCard(
    snapshot: CompanionDisplaySnapshot,
    platformLabel: String,
    statusLabel: String,
    playTimeText: String,
    speedLabel: String,
    showPerformanceRow: Boolean,
    compactHeader: Boolean,
    modifier: Modifier = Modifier
) {
    val coverShape = gameCoverShape(snapshot.gameCoverPath, neonShape(16.dp))
    val coverAspect = gameCoverAspectRatio(snapshot.gameCoverPath, GameCoverAspectRatio)
    val coverScale = gameCoverContentScale(snapshot.gameCoverPath, ContentScale.Crop)
    CompanionCardContainer(modifier = modifier) {
        if (compactHeader) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                GameCoverArt(
                    coverPath = snapshot.gameCoverPath,
                    fallbackTitle = snapshot.gameTitle,
                    modifier = Modifier
                        .width(72.dp)
                        .aspectRatio(coverAspect),
                    contentScale = coverScale,
                    shape = coverShape
                )
                Column(
                    modifier = Modifier.weight(1f),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    CompanionStatusHeader(
                        platformLabel = platformLabel,
                        statusLabel = statusLabel,
                        isPaused = snapshot.isPaused
                    )
                    Text(
                        text = snapshot.gameTitle.ifBlank { platformLabel },
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onSurface,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis
                    )
                    Text(
                        text = stringResource(R.string.emulation_play_time_badge, playTimeText),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
        } else {
            CompanionStatusHeader(
                platformLabel = platformLabel,
                statusLabel = statusLabel,
                isPaused = snapshot.isPaused
            )
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f, fill = false),
                contentAlignment = Alignment.Center
            ) {
                GameCoverArt(
                    coverPath = snapshot.gameCoverPath,
                    fallbackTitle = snapshot.gameTitle,
                    modifier = Modifier
                        .widthIn(max = 170.dp)
                        .fillMaxWidth(0.72f)
                        .aspectRatio(coverAspect),
                    contentScale = coverScale,
                    shape = coverShape
                )
            }
            Text(
                text = snapshot.gameTitle.ifBlank { platformLabel },
                style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis
            )
            Text(
                text = stringResource(R.string.emulation_play_time_badge, playTimeText),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }

        if (showPerformanceRow) {
            HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                CompanionMetricChip(
                    label = stringResource(R.string.settings_fps_metric_fps),
                    value = snapshot.fps,
                    modifier = Modifier.weight(1f)
                )
                CompanionMetricChip(
                    label = stringResource(R.string.settings_fps_metric_speed),
                    value = speedLabel,
                    modifier = Modifier.weight(1f)
                )
            }
        }
    }
}

@Composable
private fun CompanionStatusHeader(
    platformLabel: String,
    statusLabel: String,
    isPaused: Boolean
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Surface(
            shape = neonShape(10.dp),
            color = MaterialTheme.colorScheme.primary.copy(alpha = 0.14f)
        ) {
            Text(
                text = platformLabel,
                style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold),
                color = MaterialTheme.colorScheme.primary,
                modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
        Surface(
            shape = neonShape(10.dp),
            color = if (isPaused) {
                MaterialTheme.colorScheme.tertiary.copy(alpha = 0.16f)
            } else {
                MaterialTheme.colorScheme.secondary.copy(alpha = 0.16f)
            }
        ) {
            Text(
                text = statusLabel,
                style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold),
                color = if (isPaused) MaterialTheme.colorScheme.tertiary else MaterialTheme.colorScheme.secondary,
                modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}

@Composable
private fun CompanionMetricChip(
    label: String,
    value: String,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier,
        shape = neonShape(14.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.55f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f))
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(2.dp)
        ) {
            Text(
                text = label,
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
            Text(
                text = value,
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}

@Composable
private fun CompanionSaveSlotCard(
    snapshot: CompanionDisplaySnapshot,
    actions: CompanionDisplayActions
) {
    CompanionCardContainer(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text(
                text = stringResource(R.string.companion_slot_label, snapshot.currentSlot),
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface
            )
            Row(verticalAlignment = Alignment.CenterVertically) {
                val slotIconColors = IconButtonDefaults.iconButtonColors(
                    contentColor = MaterialTheme.colorScheme.primary,
                    disabledContentColor = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.38f)
                )
                IconButton(
                    onClick = actions.onPrevSlot,
                    enabled = snapshot.currentSlot > 1,
                    colors = slotIconColors
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Remove,
                        contentDescription = null
                    )
                }
                Text(
                    text = "${snapshot.currentSlot}",
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.ExtraBold),
                    color = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.padding(horizontal = 6.dp)
                )
                IconButton(
                    onClick = actions.onNextSlot,
                    enabled = snapshot.currentSlot < 10,
                    colors = slotIconColors
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Add,
                        contentDescription = null
                    )
                }
            }
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Button(
                onClick = actions.onQuickSave,
                modifier = Modifier.weight(1f),
                shape = neonShape(16.dp),
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 12.dp)
            ) {
                Icon(
                    imageVector = Icons.Rounded.Save,
                    contentDescription = null,
                    modifier = Modifier.size(18.dp)
                )
                Spacer(modifier = Modifier.width(8.dp))
                Text(
                    text = stringResource(R.string.emulation_quick_save),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            OutlinedButton(
                onClick = actions.onQuickLoad,
                modifier = Modifier.weight(1f),
                shape = neonShape(16.dp),
                colors = ButtonDefaults.outlinedButtonColors(
                    contentColor = MaterialTheme.colorScheme.onSurface
                ),
                border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline.copy(alpha = 0.72f)),
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 12.dp)
            ) {
                Icon(
                    imageVector = Icons.Rounded.Restore,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(18.dp)
                )
                Spacer(modifier = Modifier.width(8.dp))
                Text(
                    text = stringResource(R.string.emulation_quick_load),
                    color = MaterialTheme.colorScheme.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
        }
    }
}

private data class CompanionTileSpec(
    val icon: ImageVector,
    val label: String,
    val subtitle: String? = null,
    val highlighted: Boolean = false,
    val destructive: Boolean = false,
    val onClick: () -> Unit
)

@Composable
private fun CompanionQuickActionsGrid(
    snapshot: CompanionDisplaySnapshot,
    actions: CompanionDisplayActions,
    columns: Int
) {
    val tiles = listOf(
        CompanionTileSpec(
            icon = if (snapshot.isPaused) Icons.Rounded.PlayArrow else Icons.Rounded.Pause,
            label = stringResource(
                if (snapshot.isPaused) R.string.emulation_resume else R.string.emulation_pause
            ),
            highlighted = snapshot.isPaused,
            onClick = actions.onPauseToggle
        ),
        CompanionTileSpec(
            icon = Icons.Rounded.Menu,
            label = stringResource(
                if (snapshot.showMenu) R.string.emulation_close_menu else R.string.emulation_sidebar_title
            ),
            highlighted = snapshot.showMenu,
            onClick = actions.onToggleMenu
        ),
        CompanionTileSpec(
            icon = Icons.Rounded.Gamepad,
            label = stringResource(
                if (snapshot.controlsVisible) R.string.emulation_hide_controls else R.string.emulation_show_controls
            ),
            highlighted = !snapshot.controlsVisible,
            onClick = actions.onToggleControls
        ),
        actions.onToggleAudioMute?.let { mute ->
            CompanionTileSpec(
                icon = if (snapshot.audioMuted) Icons.AutoMirrored.Rounded.VolumeOff else Icons.AutoMirrored.Rounded.VolumeUp,
                label = stringResource(
                    if (snapshot.audioMuted) R.string.companion_sound_muted else R.string.companion_sound_on
                ),
                highlighted = snapshot.audioMuted,
                onClick = mute
            )
        },
        CompanionTileSpec(
            icon = Icons.Rounded.Speed,
            label = stringResource(
                if (snapshot.frameLimitEnabled) R.string.companion_speed_normal else R.string.companion_speed_fast
            ),
            highlighted = !snapshot.frameLimitEnabled,
            onClick = actions.onToggleFrameLimit
        ),
        actions.onSwapScreens?.let { swap ->
            CompanionTileSpec(
                icon = Icons.Rounded.SwapVert,
                label = stringResource(R.string.dual_swap_screens),
                highlighted = actions.gameOnSecondDisplay,
                onClick = swap
            )
        },
        CompanionTileSpec(
            icon = Icons.AutoMirrored.Rounded.ExitToApp,
            label = stringResource(R.string.emulation_exit),
            destructive = true,
            onClick = actions.onExit
        )
    ).filterNotNull()

    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        tiles.chunked(columns).forEach { rowTiles ->
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(IntrinsicSize.Max),
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                rowTiles.forEach { spec ->
                    CompanionActionTile(
                        spec = spec.copy(onClick = { if (!snapshot.isActionInProgress) spec.onClick() }),
                        enabled = true,
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxHeight()
                    )
                }
                repeat(columns - rowTiles.size) {
                    Spacer(modifier = Modifier.weight(1f))
                }
            }
        }
    }
}

@Composable
private fun CompanionActionTile(
    spec: CompanionTileSpec,
    enabled: Boolean,
    modifier: Modifier = Modifier
) {
    val containerColor: Color
    val contentColor: Color
    val borderColor: Color
    when {
        spec.destructive -> {
            containerColor = MaterialTheme.colorScheme.errorContainer.copy(alpha = 0.28f)
            contentColor = MaterialTheme.colorScheme.error
            borderColor = MaterialTheme.colorScheme.error.copy(alpha = 0.4f)
        }
        spec.highlighted -> {
            containerColor = MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.42f)
            contentColor = MaterialTheme.colorScheme.primary
            borderColor = MaterialTheme.colorScheme.primary.copy(alpha = 0.45f)
        }
        else -> {
            containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.28f)
            contentColor = MaterialTheme.colorScheme.onSurface
            borderColor = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.58f)
        }
    }

    Surface(
        modifier = modifier,
        onClick = spec.onClick,
        enabled = enabled,
        shape = neonShape(18.dp),
        color = containerColor,
        border = BorderStroke(1.dp, borderColor)
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(34.dp)
                    .clip(neonShape(10.dp))
                    .background(contentColor.copy(alpha = 0.14f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = spec.icon,
                    contentDescription = null,
                    tint = contentColor,
                    modifier = Modifier.size(19.dp)
                )
            }
            Text(
                text = spec.label,
                style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
                color = contentColor,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis
            )
            spec.subtitle?.let { sub ->
                Text(
                    text = sub,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
        }
    }
}

@Composable
private fun CompanionTelemetryDetailCard(
    snapshot: CompanionDisplaySnapshot,
    statusLabel: String,
    speedLabel: String,
    modifier: Modifier = Modifier
) {
    val speedCapLabel = stringResource(
        if (snapshot.frameLimitEnabled) R.string.companion_speed_normal else R.string.companion_speed_fast
    )
    val soundStateLabel = stringResource(
        if (snapshot.audioMuted) R.string.companion_sound_muted else R.string.companion_sound_on
    )
    CompanionCardContainer(modifier = modifier, accentHighlight = true) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Icon(
                imageVector = Icons.Rounded.OndemandVideo,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary,
                modifier = Modifier.size(20.dp)
            )
            Text(
                text = stringResource(R.string.settings_companion_mode_info),
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface
            )
        }
        if (snapshot.showPerformance) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                CompanionMetricChip(
                    label = stringResource(R.string.settings_fps_metric_fps),
                    value = snapshot.fps,
                    modifier = Modifier.weight(1f)
                )
                CompanionMetricChip(
                    label = stringResource(R.string.settings_fps_metric_speed),
                    value = speedLabel,
                    modifier = Modifier.weight(1f)
                )
            }
            if (snapshot.overlayText.isNotBlank()) {
                Surface(
                    shape = neonShape(14.dp),
                    color = MaterialTheme.colorScheme.surface.copy(alpha = 0.55f),
                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f))
                ) {
                    Text(
                        text = snapshot.overlayText,
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 12.dp, vertical = 10.dp)
                    )
                }
            }
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            CompanionMetricChip(
                label = stringResource(R.string.emulation_session_tab),
                value = statusLabel,
                modifier = Modifier.weight(1f)
            )
            CompanionMetricChip(
                label = stringResource(R.string.settings_frame_limit),
                value = speedCapLabel,
                modifier = Modifier.weight(1f)
            )
            CompanionMetricChip(
                label = stringResource(R.string.companion_slot_label, snapshot.currentSlot),
                value = soundStateLabel,
                modifier = Modifier.weight(1f)
            )
        }
    }
}

/** The window of another display has resources of its own, which know nothing about [InterfaceScale]. */
@Suppress("DEPRECATION")
@Composable
private fun ScaledForDisplay(display: Display, content: @Composable () -> Unit) {
    val scale = InterfaceScale.current
    val density = LocalDensity.current
    val scaled = if (scale == AppPreferences.DEFAULT_INTERFACE_SCALE) density else {
        val metrics = remember(display) { DisplayMetrics().also(display::getRealMetrics) }
        Density(metrics.density * scale, density.fontScale)
    }
    CompositionLocalProvider(LocalDensity provides scaled, content = content)
}
