// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.ui.emulation

import android.view.SurfaceHolder
import android.view.SurfaceView
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.absoluteOffset
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ChevronLeft
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.DragIndicator
import androidx.compose.material.icons.rounded.ScreenshotMonitor
import androidx.compose.material.icons.rounded.SwapVert
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.positionChange
import com.sbro.emucored.ui.theme.style.Surface
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.RoundRect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathFillType
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.PointerId
import androidx.compose.ui.input.pointer.PointerInputScope
import androidx.compose.ui.input.pointer.changedToDown
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.positionChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import com.sbro.emucored.R
import com.sbro.emucored.core.CoreRuntime
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.GamePlatform
import com.sbro.emucored.ui.settings.touchSettingsShown
import kotlin.math.abs
import kotlin.math.roundToInt
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

private const val TAB_IDLE_HIDE_MS = 3_000L
private val TAB_WIDTH = 42.dp
private val TAB_HEIGHT = 168.dp
private val TAB_EDGE_MARGIN = 8.dp
private val SCREEN_CORNER = 14.dp

/** How far from a corner a finger still takes hold of it. */
private val CORNER_REACH = 28.dp
private const val CORNER_REST_MS = 350L
private const val CORNER_TAP_MS = 70L

/** The frame is just wide enough for the square corners of the picture to stay inside the round ones around it. */
private val SCREEN_FRAME = SCREEN_CORNER * 0.32f

/** The height of a framed screen of this width whose picture has the given aspect. */
private fun framedHeight(width: Dp, aspect: Float): Dp =
    (width - SCREEN_FRAME * 2) / aspect + SCREEN_FRAME * 2

/**
 * Free-floating bottom screen.
 *
 * The main emulation view shows only the top 3DS screen; the bottom screen
 * lives in this movable panel. The tab works as a drag handle and can be
 * parked anywhere on the screen. The panel opens beside the tab, choosing the
 * side with enough room, and fades away after a few seconds while closed; a
 * double tap anywhere on the screen brings it back.
 */
@Composable
internal fun SecondScreenPanel(
    widthPercent: Int,
    position: Pair<Float, Float>,
    open: Boolean,
    revealSignal: Int,
    onOpenChange: (Boolean) -> Unit,
    onWidthPercentChange: (Int) -> Unit,
    onSwapScreens: () -> Unit,
    onPositionChange: (Float, Float) -> Unit,
    modifier: Modifier = Modifier,
    screenAspect: Float = 4f / 3f
) {
    val density = LocalDensity.current

    var tabActive by remember { mutableStateOf(true) }
    var interactionTick by remember { mutableIntStateOf(0) }
    LaunchedEffect(revealSignal) {
        if (revealSignal > 0) {
            tabActive = true
            interactionTick++
        }
    }
    LaunchedEffect(tabActive, interactionTick, open) {
        if (open) {
            tabActive = true
            return@LaunchedEffect
        }
        if (!tabActive) return@LaunchedEffect
        delay(TAB_IDLE_HIDE_MS)
        tabActive = false
    }
    val tabAlpha by animateFloatAsState(
        targetValue = if (tabActive || open) 1f else 0.45f,
        animationSpec = tween(durationMillis = 450),
        label = "secondScreenTabAlpha"
    )

    BoxWithConstraints(modifier = modifier) {
        val maxWidthPx = with(density) { maxWidth.toPx() }
        val maxHeightPx = with(density) { maxHeight.toPx() }
        val tabWidth = TAB_WIDTH.coerceAtMost(maxWidth.coerceAtLeast(1.dp))
        val tabHeight = TAB_HEIGHT.coerceAtMost(maxHeight.coerceAtLeast(1.dp))
        val tabWidthPx = with(density) { tabWidth.toPx() }
        val tabHeightPx = with(density) { tabHeight.toPx() }
        val tabMarginPx = with(density) { TAB_EDGE_MARGIN.toPx() }
        val availableX = (maxWidthPx - tabWidthPx - tabMarginPx * 2f).coerceAtLeast(1f)
        val availableY = (maxHeightPx - tabHeightPx - tabMarginPx * 2f).coerceAtLeast(1f)

        val minExtentPx = minOf(maxWidthPx, maxHeightPx)
        var currentWidthPercent by remember { mutableFloatStateOf(widthPercent.toFloat()) }
        LaunchedEffect(widthPercent) {
            if (abs(currentWidthPercent - widthPercent) > 0.01f) {
                currentWidthPercent = widthPercent.toFloat()
            }
        }
        val panelWidthPx = (minExtentPx * currentWidthPercent / 100f)
            .coerceIn(
                minExtentPx * AppPreferences.SECOND_SCREEN_WIDTH_MIN / 100f,
                minExtentPx * AppPreferences.SECOND_SCREEN_WIDTH_MAX / 100f
            )
            .coerceAtLeast(1f)
        val panelWidth = with(density) { panelWidthPx.toDp() }
        val panelHeight = framedHeight(panelWidth, screenAspect)
        val panelHeightPx = with(density) { panelHeight.toPx() }

        var tabX by remember { mutableFloatStateOf(position.first.coerceIn(0f, 1f)) }
        var tabY by remember { mutableFloatStateOf(position.second.coerceIn(0f, 1f)) }
        LaunchedEffect(position) {
            if (abs(tabX - position.first) > 0.01f) tabX = position.first.coerceIn(0f, 1f)
            if (abs(tabY - position.second) > 0.01f) tabY = position.second.coerceIn(0f, 1f)
        }

        val tabLeftPx = tabMarginPx + tabX * availableX
        val tabTopPx = tabMarginPx + tabY * availableY
        val tabRightPx = tabLeftPx + tabWidthPx

        // Open the panel towards the side with more room. This follows the tab
        // while it is dragged, so the panel never ends up on the wrong side of
        // the tab near a screen edge.
        val spaceRightPx = maxWidthPx - tabRightPx
        val spaceLeftPx = tabLeftPx
        val opensRight = spaceRightPx >= spaceLeftPx
        val panelLeftPx = (if (opensRight) tabRightPx else tabLeftPx - panelWidthPx)
            .coerceIn(0f, (maxWidthPx - panelWidthPx).coerceAtLeast(0f))
        val panelTopPx = (tabTopPx + tabHeightPx / 2f - panelHeightPx / 2f)
            .coerceIn(0f, (maxHeightPx - panelHeightPx).coerceAtLeast(0f))

        val grip = remember { CornerGrip() }
        val progress = remember { Animatable(if (open) 1f else 0f) }
        LaunchedEffect(open) {
            progress.animateTo(
                targetValue = if (open) 1f else 0f,
                animationSpec = tween(durationMillis = 240, easing = FastOutSlowInEasing)
            )
        }

        // Panel body: the emulated bottom screen only.
        if (progress.value > 0.01f) {
            val slideDirection = if (opensRight) -1f else 1f
            Box(
                modifier = Modifier
                    .absoluteOffset {
                        val slide = slideDirection *
                            (1f - progress.value) * panelWidthPx * 0.35f
                        IntOffset(
                            x = (panelLeftPx + slide).roundToInt(),
                            y = panelTopPx.roundToInt()
                        )
                    }
                    .size(panelWidth, panelHeight)
                    .alpha(progress.value)
                    .then(
                        if (!open) Modifier else Modifier.resizedByCorners(
                            grip = grip,
                            aspect = screenAspect,
                            onResize = { _, widthChange ->
                                currentWidthPercent = (currentWidthPercent + widthChange / minExtentPx * 100f).coerceIn(
                                    AppPreferences.SECOND_SCREEN_WIDTH_MIN.toFloat(),
                                    AppPreferences.SECOND_SCREEN_WIDTH_MAX.toFloat()
                                )
                            },
                            onResized = {
                                val next = currentWidthPercent.roundToInt()
                                    .let { it - (it % 2) }
                                    .coerceIn(
                                        AppPreferences.SECOND_SCREEN_WIDTH_MIN,
                                        AppPreferences.SECOND_SCREEN_WIDTH_MAX
                                    )
                                currentWidthPercent = next.toFloat()
                                onWidthPercentChange(next)
                            }
                        )
                    )
            ) {
                SecondScreenBody(
                    modifier = Modifier.fillMaxSize(),
                    interactive = open,
                    grip = grip,
                    // The surface neither fades nor slides smoothly: it joins once the panel stands.
                    showScreen = open && progress.value >= 1f
                )
            }
        }

        // Floating toolbar tab. The whole tab is a drag handle; taps still
        // reach the buttons because the parent handler only consumes drags.
        Box(
            modifier = Modifier
                .absoluteOffset { IntOffset(tabLeftPx.roundToInt(), tabTopPx.roundToInt()) }
                .alpha(tabAlpha)
                .pointerInput(availableX, availableY) {
                    detectDragGestures(
                        onDragEnd = { onPositionChange(tabX, tabY) },
                        onDragCancel = { onPositionChange(tabX, tabY) }
                    ) { change, dragAmount ->
                        change.consume()
                        interactionTick++
                        tabActive = true
                        tabX = (tabX + dragAmount.x / availableX).coerceIn(0f, 1f)
                        tabY = (tabY + dragAmount.y / availableY).coerceIn(0f, 1f)
                    }
                }
        ) {
            SecondScreenToolbarTab(
                open = open,
                opensRight = opensRight,
                width = tabWidth,
                height = tabHeight,
                onToggle = {
                    interactionTick++
                    tabActive = true
                    onOpenChange(!open)
                },
                onSwapScreens = {
                    interactionTick++
                    tabActive = true
                    onSwapScreens()
                }
            )
        }
    }
}

/**
 * How the second screen is shown. Without [touch] nobody could pull the panel out or move the window, so there
 * the handhelds have both screens in one picture, and the GamePad of the Wii U is a plain window in the corner.
 */
internal fun secondScreenModeFor(platform: GamePlatform, chosen: Int, touch: Boolean): Int = when {
    touch || chosen == AppPreferences.SECOND_SCREEN_MODE_INTEGRATED -> chosen
    platform == GamePlatform.WIIU -> AppPreferences.SECOND_SCREEN_MODE_FLOATING
    else -> AppPreferences.SECOND_SCREEN_MODE_INTEGRATED
}

/**
 * Bottom screen as a free-floating window. Drag its handle to park it in any
 * corner, resize it from the corner grip, dock it back into the edge panel or
 * close it entirely.
 */
@Composable
internal fun FloatingSecondScreen(
    position: Pair<Float, Float>,
    sizePercent: Int,
    onPositionChange: (Float, Float) -> Unit,
    onSizePercentChange: (Int) -> Unit,
    onSwapScreens: () -> Unit,
    onDock: () -> Unit,
    onClose: () -> Unit,
    modifier: Modifier = Modifier,
    screenAspect: Float = 4f / 3f
) {
    val density = LocalDensity.current
    if (!touchSettingsShown()) {
        BoxWithConstraints(modifier.padding(horizontal = 48.dp, vertical = 27.dp)) {
            val height = maxHeight * (sizePercent / 100f)
            FramedSecondaryScreen(
                color = Color.Black,
                modifier = Modifier
                    .align(Alignment.BottomEnd)
                    .size((height - SCREEN_FRAME * 2) * screenAspect + SCREEN_FRAME * 2, height)
                    .clip(RoundedCornerShape(SCREEN_CORNER))
            )
        }
        return
    }
    BoxWithConstraints(modifier = modifier) {
        val maxWidthPx = with(density) { maxWidth.toPx() }
        val maxHeightPx = with(density) { maxHeight.toPx() }
        val referenceExtentPx = minOf(maxWidthPx, maxHeightPx)
        var currentSizePercent by remember { mutableFloatStateOf(sizePercent.toFloat()) }
        LaunchedEffect(sizePercent) {
            if (abs(currentSizePercent - sizePercent) > 0.01f) {
                currentSizePercent = sizePercent.toFloat()
            }
        }
        val maxWindowWidthPx = (maxWidthPx * 0.8f).coerceAtLeast(1f)
        val minWindowWidthPx = 220f.coerceAtMost(maxWindowWidthPx)
        fun widthAt(percent: Float) = (referenceExtentPx * percent / 100f)
            .coerceIn(minWindowWidthPx, maxWindowWidthPx)
        val windowWidthPx = widthAt(currentSizePercent)
        val windowWidth = with(density) { windowWidthPx.toDp() }
        val handleHeight = 30.dp
        val screenHeight = framedHeight(windowWidth, screenAspect)

        var currentX by remember { mutableFloatStateOf(position.first.coerceIn(0f, 1f)) }
        var currentY by remember { mutableFloatStateOf(position.second.coerceIn(0f, 1f)) }
        LaunchedEffect(position) {
            if (abs(currentX - position.first) > 0.01f) currentX = position.first.coerceIn(0f, 1f)
            if (abs(currentY - position.second) > 0.01f) currentY = position.second.coerceIn(0f, 1f)
        }

        fun heightAt(width: Float) = with(density) {
            (framedHeight(width.toDp(), screenAspect) + handleHeight).toPx()
        }
        val windowHeightPx = heightAt(windowWidthPx)
        val availableX = (maxWidthPx - windowWidthPx).coerceAtLeast(1f)
        val availableY = (maxHeightPx - windowHeightPx).coerceAtLeast(1f)
        val grip = remember { CornerGrip() }

        /** The corner across from the one that is held stays where it is. */
        fun resize(corner: Alignment, percent: Float) {
            val left = corner == Alignment.TopStart || corner == Alignment.BottomStart
            val top = corner == Alignment.TopStart || corner == Alignment.TopEnd
            val oldWidth = widthAt(currentSizePercent)
            val oldHeight = heightAt(oldWidth)
            val width = widthAt(percent)
            val height = heightAt(width)
            val x = currentX * (maxWidthPx - oldWidth).coerceAtLeast(1f) + if (left) oldWidth - width else 0f
            val y = currentY * (maxHeightPx - oldHeight).coerceAtLeast(1f) + if (top) oldHeight - height else 0f
            currentSizePercent = percent
            currentX = (x / (maxWidthPx - width).coerceAtLeast(1f)).coerceIn(0f, 1f)
            currentY = (y / (maxHeightPx - height).coerceAtLeast(1f)).coerceIn(0f, 1f)
        }

        Box(
            modifier = Modifier
                .absoluteOffset {
                    IntOffset(
                        (currentX * availableX).roundToInt(),
                        (currentY * availableY).roundToInt()
                    )
                }
                .width(windowWidth)
                .resizedByCorners(
                    grip = grip,
                    aspect = screenAspect,
                    onResize = { corner, widthChange ->
                        resize(
                            corner,
                            (currentSizePercent + widthChange / referenceExtentPx * 100f).coerceIn(
                                AppPreferences.SECOND_SCREEN_FLOAT_SIZE_MIN.toFloat(),
                                AppPreferences.SECOND_SCREEN_FLOAT_SIZE_MAX.toFloat()
                            )
                        )
                    },
                    onResized = { corner ->
                        val size = currentSizePercent.roundToInt().coerceIn(
                            AppPreferences.SECOND_SCREEN_FLOAT_SIZE_MIN,
                            AppPreferences.SECOND_SCREEN_FLOAT_SIZE_MAX
                        )
                        resize(corner, size.toFloat())
                        onSizePercentChange(size)
                        onPositionChange(currentX, currentY)
                    }
                )
                .clip(RoundedCornerShape(SCREEN_CORNER))
                .background(MaterialTheme.colorScheme.surfaceVariant)
                .border(
                    BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.30f)),
                    RoundedCornerShape(SCREEN_CORNER)
                )
        ) {
            Column {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(handleHeight)
                        .pointerInput(availableX, availableY) {
                            detectDragGestures(
                                onDragEnd = { onPositionChange(currentX, currentY) },
                                onDragCancel = { onPositionChange(currentX, currentY) }
                            ) { change, dragAmount ->
                                change.consume()
                                currentX = (currentX + dragAmount.x / availableX).coerceIn(0f, 1f)
                                currentY = (currentY + dragAmount.y / availableY).coerceIn(0f, 1f)
                            }
                        },
                    horizontalArrangement = Arrangement.spacedBy(2.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Spacer(Modifier.width(4.dp))
                    FloatingWindowButton(
                        icon = Icons.Rounded.SwapVert,
                        description = R.string.emulation_second_screen_swap,
                        onClick = onSwapScreens
                    )
                    // In the middle: a finger at a corner resizes the window
                    Icon(
                        imageVector = Icons.Rounded.DragIndicator,
                        contentDescription = stringResource(R.string.emulation_second_screen_move),
                        tint = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.75f),
                        modifier = Modifier
                            .weight(1f)
                            .size(18.dp)
                    )
                    FloatingWindowButton(
                        icon = Icons.Rounded.ScreenshotMonitor,
                        description = R.string.settings_second_screen_panel,
                        onClick = onDock
                    )
                    FloatingWindowButton(
                        icon = Icons.Rounded.Close,
                        description = R.string.emulation_second_screen_hide,
                        onClick = onClose
                    )
                    Spacer(Modifier.width(4.dp))
                }
                FramedSecondaryScreen(
                    color = MaterialTheme.colorScheme.surfaceVariant,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(screenHeight),
                    grip = grip
                )
            }
        }
    }
}

@Composable
private fun FloatingWindowButton(
    icon: ImageVector,
    description: Int,
    onClick: () -> Unit
) {
    Box(
        modifier = Modifier
            .size(24.dp)
            .clip(RoundedCornerShape(8.dp))
            .clickable(onClick = onClick),
        contentAlignment = Alignment.Center
    ) {
        Icon(
            imageVector = icon,
            contentDescription = stringResource(description),
            tint = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.size(16.dp)
        )
    }
}

@Composable
private fun SecondScreenToolbarTab(
    open: Boolean,
    opensRight: Boolean,
    width: Dp,
    height: Dp,
    onToggle: () -> Unit,
    onSwapScreens: () -> Unit
) {
    val chevron = if (open == opensRight) {
        Icons.Rounded.ChevronLeft
    } else {
        Icons.Rounded.ChevronRight
    }
    val tabShape = RoundedCornerShape(16.dp)
    Box(
        modifier = Modifier
            .size(width = width, height = height)
            .clip(tabShape)
            .background(
                MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.92f),
                tabShape
            )
            .border(
                BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.45f)),
                tabShape
            )
    ) {
        Column(
            modifier = Modifier.fillMaxSize(),
            verticalArrangement = Arrangement.Center,
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            TabActionIcon(
                icon = Icons.Rounded.SwapVert,
                description = R.string.emulation_second_screen_swap,
                onClick = onSwapScreens
            )
            Spacer(Modifier.height(4.dp))
            Icon(
                imageVector = Icons.Rounded.DragIndicator,
                contentDescription = stringResource(R.string.emulation_second_screen_move),
                tint = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.7f),
                modifier = Modifier.size(20.dp)
            )
            Spacer(Modifier.height(4.dp))
            Box(
                modifier = Modifier
                    .size(width = 34.dp, height = 46.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .background(
                        MaterialTheme.colorScheme.surface.copy(alpha = 0.35f),
                        RoundedCornerShape(12.dp)
                    )
                    .clickable(onClick = onToggle),
                contentAlignment = Alignment.Center
            ) {
                Column(
                    verticalArrangement = Arrangement.Center,
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    Icon(
                        imageVector = Icons.Rounded.ScreenshotMonitor,
                        contentDescription = stringResource(R.string.emulation_second_screen),
                        tint = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier.size(19.dp)
                    )
                    Spacer(Modifier.height(2.dp))
                    Icon(
                        imageVector = chevron,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier.size(16.dp)
                    )
                }
            }
        }
    }
}

@Composable
private fun TabActionIcon(
    icon: ImageVector,
    description: Int,
    onClick: () -> Unit
) {
    Box(
        modifier = Modifier
            .size(34.dp)
            .clip(RoundedCornerShape(10.dp))
            .clickable(onClick = onClick),
        contentAlignment = Alignment.Center
    ) {
        Icon(
            imageVector = icon,
            contentDescription = stringResource(description),
            tint = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.size(20.dp)
        )
    }
}

@Composable
private fun SecondScreenBody(
    modifier: Modifier = Modifier,
    interactive: Boolean,
    grip: CornerGrip,
    showScreen: Boolean
) {
    Surface(
        shape = RoundedCornerShape(SCREEN_CORNER),
        color = Color.Black,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.22f)),
        modifier = modifier
    ) {
        if (showScreen) FramedSecondaryScreen(
            color = Color.Black,
            modifier = Modifier.fillMaxSize(),
            interactive = interactive,
            grip = grip
        )
    }
}

/** The finger at a corner of the second screen, while it is not known whether it resizes the screen or plays. */
private class CornerGrip {
    var finger: PointerId? = null
}

/**
 * Any corner can be dragged to resize the second screen. [onResize] gets the corner and how much wider the screen
 * becomes, so that the corner stays under the finger. Everything else, a tap included, goes on to what lies below.
 */
@Composable
private fun Modifier.resizedByCorners(
    grip: CornerGrip,
    aspect: Float,
    onResize: (Alignment, Float) -> Unit,
    onResized: (Alignment) -> Unit
): Modifier {
    val resize by rememberUpdatedState(onResize)
    val resized by rememberUpdatedState(onResized)
    return pointerInput(grip, aspect) {
        awaitEachGesture {
            val down = awaitFirstDown(requireUnconsumed = false, pass = PointerEventPass.Initial)
            val reach = CORNER_REACH.toPx()
            val left = down.position.x < reach
            val top = down.position.y < reach
            if (!left && down.position.x < size.width - reach || !top && down.position.y < size.height - reach) {
                return@awaitEachGesture
            }
            val corner = when {
                left && top -> Alignment.TopStart
                top -> Alignment.TopEnd
                left -> Alignment.BottomStart
                else -> Alignment.BottomEnd
            }
            grip.finger = down.id
            var moved = Offset.Zero
            var resizing = false
            try {
                while (true) {
                    val change = awaitPointerEvent(PointerEventPass.Initial).changes
                        .firstOrNull { it.id == down.id } ?: break
                    if (!change.pressed || grip.finger != down.id) break
                    moved += change.positionChange()
                    if (!resizing && moved.getDistance() < viewConfiguration.touchSlop) continue
                    resizing = true
                    change.consume()
                    val out = Offset(if (left) -moved.x else moved.x, if (top) -moved.y else moved.y)
                    resize(corner, aspect * (aspect * out.x + out.y) / (aspect * aspect + 1f))
                    moved = Offset.Zero
                }
            } finally {
                if (grip.finger == down.id) grip.finger = null
                if (resizing) resized(corner)
            }
        }
    }
}

/**
 * The second screen in a frame with round corners. The picture is a surface of its own under this window, which no
 * clip reaches: its corners stay square. So the frame is drawn over them, and must be opaque.
 */
@Composable
private fun FramedSecondaryScreen(
    color: Color,
    modifier: Modifier = Modifier,
    interactive: Boolean = true,
    grip: CornerGrip? = null
) {
    Box(
        modifier.drawWithCache {
            val width = SCREEN_FRAME.toPx()
            val corner = CornerRadius(SCREEN_CORNER.toPx() - width)
            val frame = Path().apply {
                fillType = PathFillType.EvenOdd
                addRect(Rect(0f, 0f, size.width, size.height))
                addRoundRect(RoundRect(width, width, size.width - width, size.height - width, corner))
            }
            onDrawWithContent {
                drawContent()
                drawPath(frame, color)
            }
        }
    ) {
        SecondaryScreenSurface(Modifier.fillMaxSize().padding(SCREEN_FRAME), interactive, grip)
        if (grip != null) Icon(
            imageVector = Icons.Rounded.DragIndicator,
            contentDescription = stringResource(R.string.settings_second_screen_width),
            tint = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.55f),
            modifier = Modifier.align(Alignment.BottomEnd).padding(9.dp).size(14.dp)
        )
    }
}

/**
 * The core presents its secondary window into this view. The surface goes to the
 * screen by itself: the window with the controls is not redrawn for every frame
 * of the game, and the picture is not one frame late.
 */
@Composable
private fun SecondaryScreenSurface(
    modifier: Modifier = Modifier,
    interactive: Boolean = true,
    grip: CornerGrip? = null
) {
    val touchActive = remember { mutableStateOf(false) }
    DisposableEffect(interactive) {
        onDispose {
            if (touchActive.value) {
                touchActive.value = false
                val _ = CoreRuntime.onSecondaryTouch(0f, 0f, false)
            }
        }
    }
    AndroidView(
        factory = { ctx ->
            SurfaceView(ctx).apply {
                // Above the game's own surface, below the window with the controls.
                setZOrderMediaOverlay(true)
                holder.addCallback(object : SurfaceHolder.Callback {
                    override fun surfaceCreated(holder: SurfaceHolder) = Unit

                    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
                        EmulatorBridge.onSecondarySurfaceChanged(holder.surface, width, height)
                    }

                    override fun surfaceDestroyed(holder: SurfaceHolder) {
                        if (touchActive.value) {
                            touchActive.value = false
                            val _ = CoreRuntime.onSecondaryTouch(0f, 0f, false)
                        }
                        EmulatorBridge.onSecondarySurfaceDestroyed(holder.surface)
                    }
                })
            }
        },
        modifier = if (interactive) {
            modifier.pointerInput(touchActive, grip) {
                coroutineScope { forwardSecondaryTouches(touchActive, grip, this) }
            }
        } else {
            modifier
        }
    )
}

/**
 * Gives the core the finger that touches this screen. The finger is told apart from the others: while a
 * button or the stick is held, a touch here is the second one, and whole motion events would hide it.
 * A finger at a corner may be there to resize the screen: the game gets it when it is lifted or rests.
 */
private suspend fun PointerInputScope.forwardSecondaryTouches(
    touchActive: MutableState<Boolean>,
    grip: CornerGrip?,
    scope: CoroutineScope
) {
    awaitPointerEventScope {
        var finger: PointerId? = null
        var atCorner: PointerId? = null
        var corner = Offset.Zero
        try {
            while (true) {
                val event = if (atCorner == null) awaitPointerEvent()
                    else withTimeoutOrNull(CORNER_REST_MS) { awaitPointerEvent() }
                if (event == null) {
                    grip?.finger = null
                    if (CoreRuntime.onSecondaryTouch(corner.x, corner.y, true)) {
                        finger = atCorner
                        touchActive.value = true
                    }
                    atCorner = null
                    continue
                }
                for (change in event.changes) {
                    val x = change.position.x
                    val y = change.position.y
                    when {
                        change.id == atCorner -> if (change.isConsumed) {
                            atCorner = null
                        } else if (!change.pressed) {
                            atCorner = null
                            if (finger == null) scope.launch {
                                if (CoreRuntime.onSecondaryTouch(x, y, true)) {
                                    touchActive.value = true
                                    delay(CORNER_TAP_MS)
                                    touchActive.value = false
                                    val _ = CoreRuntime.onSecondaryTouch(x, y, false)
                                }
                            }
                        }
                        finger == null && change.changedToDown() && grip?.finger == change.id -> {
                            atCorner = change.id
                            corner = change.position
                        }
                        change.id == finger -> if (change.pressed) {
                            if (change.positionChanged()) CoreRuntime.onSecondaryTouchMoved(x, y)
                        } else {
                            finger = null
                            touchActive.value = false
                            val _ = CoreRuntime.onSecondaryTouch(x, y, false)
                        }
                        finger == null && change.changedToDown() && CoreRuntime.onSecondaryTouch(x, y, true) -> {
                            finger = change.id
                            touchActive.value = true
                        }
                    }
                    change.consume()
                }
            }
        } finally {
            // The screen goes away or stops taking touches under the finger: the game must not keep it pressed.
            if (finger != null) {
                touchActive.value = false
                val _ = CoreRuntime.onSecondaryTouch(0f, 0f, false)
            }
        }
    }
}
