// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common

import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpOffset
import androidx.compose.ui.unit.dp
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.OverlayControlLayout

data class OverlayCanvasButtonSpec(
    val id: String,
    val drawableRes: Int,
    val width: Dp,
    val height: Dp,
    val baseX: Dp,
    val baseY: Dp,
    val x: Dp,
    val y: Dp,
    val shape: Shape,
    val opacity: Int,
    val visible: Boolean
)

data class OverlayCanvasStickSpec(
    val id: String,
    val size: Dp,
    val widthScale: Int,
    val baseX: Dp,
    val baseY: Dp,
    val x: Dp,
    val y: Dp,
    val opacity: Int,
    val visible: Boolean
)

data class OverlayCanvasDpadClusterSpec(
    val id: String,
    val size: Dp,
    val baseX: Dp,
    val baseY: Dp,
    val x: Dp,
    val y: Dp,
    val opacity: Int,
    val visible: Boolean,
    val directionOffsets: Map<OverlayDpadDirection, DpOffset> = emptyMap(),
    val surface: OverlayDpadClusterSurface = OverlayDpadClusterSurface(DpOffset.Zero, size, size),
    // Set for the stick-toggle D-pad: it replaces this stick while active.
    val replacesStickId: String? = null
)

data class OverlayCanvasLayout(
    val leftShoulders: List<OverlayCanvasButtonSpec>,
    val rightShoulders: List<OverlayCanvasButtonSpec>,
    val dpadButtons: List<OverlayCanvasButtonSpec>,
    val dpadCluster: OverlayCanvasDpadClusterSpec?,
    val actionButtons: List<OverlayCanvasButtonSpec>,
    val centerButtons: List<OverlayCanvasButtonSpec>,
    val leftStick: OverlayCanvasStickSpec?,
    val rightStick: OverlayCanvasStickSpec?,
    val toggleDpad: OverlayCanvasDpadClusterSpec? = null
) {
    val allButtons: List<OverlayCanvasButtonSpec> = buildList {
        addAll(leftShoulders)
        addAll(rightShoulders)
        addAll(dpadButtons)
        addAll(actionButtons)
        addAll(centerButtons)
    }

    fun button(id: String): OverlayCanvasButtonSpec? = allButtons.firstOrNull { it.id == id }

    fun stick(id: String): OverlayCanvasStickSpec? = when (id) {
        leftStick?.id -> leftStick
        rightStick?.id -> rightStick
        else -> null
    }

}

fun buildOverlayCanvasLayout(
    canvasWidth: Dp,
    canvasHeight: Dp,
    density: Density,
    scaleFactor: Float,
    stickScaleFactor: Float,
    dpadOffset: Pair<Float, Float>,
    lstickOffset: Pair<Float, Float>,
    rstickOffset: Pair<Float, Float>,
    actionOffset: Pair<Float, Float>,
    lbtnOffset: Pair<Float, Float>,
    rbtnOffset: Pair<Float, Float>,
    centerOffset: Pair<Float, Float>,
    controlLayouts: Map<String, OverlayControlLayout>,
    safeLeftInset: Dp,
    safeRightInset: Dp,
    safeTopInset: Dp,
    safeBottomInset: Dp,
    previewMode: Boolean = false,
    stickToggleTarget: Int = AppPreferences.DEFAULT_STICK_TOGGLE_TARGET,
    dsMode: Boolean = false,
    /** The controls lie over a landscape picture with the game's touchscreen in its middle. */
    touchscreenInMiddle: Boolean = false,
    consolePolicy: ConsoleOverlayPolicy = ConsoleOverlayPolicy.forPlatform(com.sbro.emucored.core.platform.ConsolePlatform.N3DS)
): OverlayCanvasLayout {
    fun pxToDp(value: Float): Dp = with(density) { value.toDp() }

    val isLandscape = canvasWidth >= canvasHeight

    fun layoutFor(id: String, defaultScale: Int = 100): OverlayControlLayout {
        val stored = controlLayouts[id]
            ?: AppPreferences.defaultOverlayControlLayouts(defaultScale)[id]
            ?: OverlayControlLayout(scale = defaultScale)
        return if (consolePolicy.supportsControl(id)) stored else stored.copy(visible = false)
    }

    val leftStickLayout = layoutFor("left_stick", (stickScaleFactor * 100f).toInt())
        .let { if (dsMode) it.copy(visible = false) else it }
    val rightStickLayout = layoutFor("right_stick", (stickScaleFactor * 100f).toInt())
        .let {
            when {
                dsMode -> it.copy(visible = false)
                consolePolicy.platform == com.sbro.emucored.core.platform.ConsolePlatform.N64 -> it.copy(surfaceOnly = false)
                else -> it
            }
        }
    val extraDpadLayout = layoutFor("dpad_cluster")
        .let { if (dsMode) it.copy(visible = false) else it }
    val responsiveScale = calculateOverlayResponsiveScale(
        canvasWidth = canvasWidth,
        canvasHeight = canvasHeight,
        safeLeftInset = safeLeftInset,
        safeRightInset = safeRightInset,
        safeTopInset = safeTopInset,
        safeBottomInset = safeBottomInset,
        requestedScale = scaleFactor,
        stickScale = stickScaleFactor,
        extraDpadVisible = extraDpadLayout.visible,
        leftStickVisible = leftStickLayout.visible,
        leftStickFootprintScale = if (leftStickLayout.surfaceOnly) {
            (leftStickLayout.widthScale / 100f).coerceAtLeast(1f)
        } else {
            1f
        },
        rightStickVisible = rightStickLayout.visible,
        rightStickFootprintScale = if (rightStickLayout.surfaceOnly) {
            (rightStickLayout.widthScale / 100f).coerceAtLeast(1f)
        } else {
            1f
        },
        isLandscape = isLandscape,
        dsMode = dsMode
    )
    val dpadSize = ((if (dsMode) DsOverlayGeometry.dpadButton * 3f else if (isLandscape) 130f else 150f) * responsiveScale).dp
    val actionSize = ((if (dsMode) DsOverlayGeometry.actionButton * 3.1f else if (isLandscape) 130f else 150f) * responsiveScale).dp
    val analogSize = ((if (isLandscape) 120 else 140) * responsiveScale * stickScaleFactor).dp
    val shoulderW = ((if (dsMode) DsOverlayGeometry.shoulderWidth else if (isLandscape) 65f else 72f) * responsiveScale).dp
    val shoulderH = ((if (dsMode) DsOverlayGeometry.shoulderHeight else if (isLandscape) 32f else 36f) * responsiveScale).dp
    val centerW = ((if (isLandscape) 60 else 68) * responsiveScale).dp
    val centerH = ((if (dsMode) DsOverlayGeometry.centerHeight else if (isLandscape) 26f else 30f) * responsiveScale).dp
    val wideCenterW = centerW * 1.2f
    val centerInlineGap = (if (isLandscape) OverlayCenterInlineGapLandscape else OverlayCenterInlineGapPortrait) * responsiveScale
    val clusterGap = (if (dsMode) DsOverlayGeometry.dpadButton.dp else if (isLandscape) OverlayClusterGapLandscape else OverlayClusterGapPortrait) * responsiveScale
    val actionGap = (if (dsMode) DsOverlayGeometry.actionButton.dp else if (isLandscape) OverlayActionGapLandscape else OverlayActionGapPortrait) * responsiveScale
    val dpadButtonSize = if (dsMode) (DsOverlayGeometry.dpadButton * responsiveScale).dp else dpadSize / 3f
    val actionButtonSize = if (dsMode) (DsOverlayGeometry.actionButton * responsiveScale).dp else actionSize / 3.1f
    val dpadStep = overlayClusterStep(dpadButtonSize, clusterGap)
    val actionStep = overlayClusterStep(actionButtonSize, actionGap)
    val dpadClusterExtent = dpadStep + dpadButtonSize
    val actionClusterExtent = actionStep + actionButtonSize
    val extraDpadSize = dpadClusterExtent * (extraDpadLayout.scale / 100f)
    val dpadCenterOffset = (dpadClusterExtent - dpadButtonSize) / 2f
    val actionCenterOffset = (actionClusterExtent - actionButtonSize) / 2f
    val edgePadding = (if (isLandscape) 16.dp else 10.dp) * responsiveScale
    // Shoulder buttons used to hug the cutout/system-bar edge, which made the whole
    // controller look top-heavy and uncomfortable to reach on tall phones. Keep a
    // deliberate, scale-aware breathing zone while still honoring asymmetric insets.
    val verticalPadding = (if (dsMode) DsOverlayGeometry.verticalPadding.dp else if (isLandscape) 22.dp else 16.dp) * responsiveScale
    // Keep the controller visually centered even when a landscape camera cutout or
    // navigation inset exists on only one side. The larger inset is mirrored so the
    // physical left and right margins remain equal while both sides stay safe.
    val horizontalSafeInset = maxOf(safeLeftInset, safeRightInset)
    val edgePadStart = horizontalSafeInset + edgePadding
    val edgePadEnd = horizontalSafeInset + edgePadding
    val edgePadTop = safeTopInset + verticalPadding
    val contentBottom = canvasHeight - safeBottomInset - verticalPadding
    val sectionGap = (if (dsMode) DsOverlayGeometry.sectionGap.dp else 12.dp) * responsiveScale

    fun customOffset(
        offset: Pair<Float, Float>,
        defaultX: Float,
        defaultY: Float
    ): Pair<Dp, Dp> =
        pxToDp(offset.first - defaultX) to pxToDp(offset.second - defaultY)

    val dpadAdjustment = customOffset(
        dpadOffset,
        AppPreferences.DEFAULT_DPAD_OFFSET_X,
        AppPreferences.DEFAULT_DPAD_OFFSET_Y
    )
    val leftStickAdjustment = customOffset(
        lstickOffset,
        AppPreferences.DEFAULT_LSTICK_OFFSET_X,
        AppPreferences.DEFAULT_LSTICK_OFFSET_Y
    )
    val rightStickAdjustment = customOffset(
        rstickOffset,
        AppPreferences.DEFAULT_RSTICK_OFFSET_X,
        AppPreferences.DEFAULT_RSTICK_OFFSET_Y
    )
    val actionAdjustment = customOffset(
        actionOffset,
        AppPreferences.DEFAULT_ACTION_OFFSET_X,
        AppPreferences.DEFAULT_ACTION_OFFSET_Y
    )
    val leftShoulderAdjustment = customOffset(
        lbtnOffset,
        AppPreferences.DEFAULT_LBTN_OFFSET_X,
        AppPreferences.DEFAULT_LBTN_OFFSET_Y
    )
    val rightShoulderAdjustment = customOffset(
        rbtnOffset,
        AppPreferences.DEFAULT_RBTN_OFFSET_X,
        AppPreferences.DEFAULT_RBTN_OFFSET_Y
    )
    val centerAdjustment = customOffset(
        centerOffset,
        AppPreferences.DEFAULT_CENTER_OFFSET_X,
        AppPreferences.DEFAULT_CENTER_OFFSET_Y
    )

    val leftStickSize = analogSize * (leftStickLayout.scale / (stickScaleFactor * 100f).coerceAtLeast(1f))
    val leftStickPanelWidth = if (leftStickLayout.surfaceOnly) {
        leftStickSize * (leftStickLayout.widthScale / 100f).coerceAtLeast(1f)
    } else {
        leftStickSize
    }
    val primaryExtent = if (dsMode) maxOf(dpadClusterExtent, actionClusterExtent)
        else maxOf(dpadClusterExtent, actionClusterExtent, leftStickSize)
    val centerBaseY = contentBottom - centerH + centerAdjustment.second
    val primaryTop = centerBaseY - sectionGap - primaryExtent

    fun buttonSpec(
        id: String,
        width: Dp,
        height: Dp,
        baseX: Dp,
        baseY: Dp,
        shape: Shape,
        visible: Boolean
    ): OverlayCanvasButtonSpec {
        val layout = layoutFor(id)
        val actualWidth = width * (layout.scale / 100f)
        val actualHeight = height * (layout.scale / 100f)
        val currentBaseX = when {
            id == "r" || id == "zr" -> baseX - (actualWidth - width)
            else -> baseX
        }
        return OverlayCanvasButtonSpec(
            id = id,
            drawableRes = requireNotNull(overlayDrawableForControl(id)),
            width = actualWidth,
            height = actualHeight,
            baseX = currentBaseX,
            baseY = baseY,
            x = currentBaseX + pxToDp(layout.offset.first),
            y = baseY + pxToDp(layout.offset.second),
            shape = shape,
            opacity = layout.opacity,
            visible = if (dsMode && id in setOf("dpad_up", "dpad_down", "dpad_left", "dpad_right")) {
                true
            } else {
                visible && layout.visible
            }
        )
    }

    // The 3DS has two shoulder buttons per side (L/ZL and R/ZR), so the
    // shoulder stack reserves room for both rows.
    val shoulderStackHeight = shoulderH * 2.15f
    val shoulderRowBaseY = if (isLandscape) {
        maxOf(edgePadTop, primaryTop - sectionGap - shoulderStackHeight)
    } else {
        edgePadTop
    }
    val leftShoulderBaseX = edgePadStart + leftShoulderAdjustment.first
    val leftShoulderBaseY = shoulderRowBaseY + leftShoulderAdjustment.second
    val leftShoulders = listOf(
        buttonSpec(
            id = "l",
            width = shoulderW,
            height = shoulderH,
            baseX = leftShoulderBaseX,
            baseY = leftShoulderBaseY,
            shape = RoundedCornerShape(10.dp),
            visible = true
        ),
        buttonSpec(
            id = "zl",
            width = shoulderW,
            height = shoulderH,
            baseX = leftShoulderBaseX,
            baseY = leftShoulderBaseY + shoulderH * 1.15f,
            shape = RoundedCornerShape(10.dp),
            visible = !dsMode
        )
    )

    val rightShoulderColumnBaseX = canvasWidth - edgePadEnd + rightShoulderAdjustment.first - shoulderW
    val rightShoulderBaseY = shoulderRowBaseY + rightShoulderAdjustment.second
    // The panel under the DS screens has no room for a second row above the face buttons.
    val secondShoulderBeside = dsMode && shoulderRowBaseY + shoulderStackHeight > primaryTop
    val rightShoulders = listOf(
        buttonSpec(
            id = "r",
            width = shoulderW,
            height = shoulderH,
            baseX = rightShoulderColumnBaseX,
            baseY = rightShoulderBaseY,
            shape = RoundedCornerShape(10.dp),
            visible = true
        ),
        buttonSpec(
            id = "zr",
            width = shoulderW,
            height = shoulderH,
            baseX = if (secondShoulderBeside) rightShoulderColumnBaseX - shoulderW - sectionGap else rightShoulderColumnBaseX,
            baseY = if (secondShoulderBeside) rightShoulderBaseY else rightShoulderBaseY + shoulderH * 1.15f,
            shape = RoundedCornerShape(10.dp),
            visible = true
        )
    )

    val leftStickBase = (primaryExtent - leftStickSize) / 2f
    val primaryControlGap = (if (isLandscape) {
        OverlayPrimaryControlGapLandscape
    } else {
        OverlayPrimaryControlGapPortrait
    }) * responsiveScale
    // The left stick keeps its slot next to the D-pad position even when the D-pad is
    // hidden, so toggling one control's visibility never makes another jump across
    // the canvas (and the editor preview stays stable while arranging controls).
    val leftStickRowStart = edgePadStart + extraDpadSize + primaryControlGap
    val leftStickBaseY = primaryTop + leftStickBase
    val leftStick = OverlayCanvasStickSpec(
        id = "left_stick",
        size = leftStickSize,
        widthScale = leftStickLayout.widthScale,
        baseX = leftStickRowStart + (leftStickPanelWidth - leftStickSize) / 2f + leftStickAdjustment.first,
        baseY = leftStickBaseY + leftStickAdjustment.second,
        x = leftStickRowStart + (leftStickPanelWidth - leftStickSize) / 2f + leftStickAdjustment.first + pxToDp(leftStickLayout.offset.first),
        y = leftStickBaseY + leftStickAdjustment.second + pxToDp(leftStickLayout.offset.second),
        opacity = leftStickLayout.opacity,
        visible = leftStickLayout.visible
    )

    val showDpad = !leftStickLayout.visible && !extraDpadLayout.visible
    val dpadClusterLeft = edgePadStart + dpadAdjustment.first
    val dpadClusterTop = primaryTop + (primaryExtent - dpadClusterExtent) / 2f + dpadAdjustment.second
    val dpadButtons = listOf(
        buttonSpec(
            id = "dpad_up",
            width = dpadButtonSize,
            height = dpadButtonSize,
            baseX = dpadClusterLeft + dpadCenterOffset,
            baseY = dpadClusterTop,
            shape = RoundedCornerShape(8.dp),
            visible = showDpad
        ),
        buttonSpec(
            id = "dpad_down",
            width = dpadButtonSize,
            height = dpadButtonSize,
            baseX = dpadClusterLeft + dpadCenterOffset,
            baseY = dpadClusterTop + dpadStep,
            shape = RoundedCornerShape(8.dp),
            visible = showDpad
        ),
        buttonSpec(
            id = "dpad_left",
            width = dpadButtonSize,
            height = dpadButtonSize,
            baseX = dpadClusterLeft,
            baseY = dpadClusterTop + dpadCenterOffset,
            shape = RoundedCornerShape(8.dp),
            visible = showDpad
        ),
        buttonSpec(
            id = "dpad_right",
            width = dpadButtonSize,
            height = dpadButtonSize,
            baseX = dpadClusterLeft + dpadStep,
            baseY = dpadClusterTop + dpadCenterOffset,
            shape = RoundedCornerShape(8.dp),
            visible = showDpad
        )
    )

    // Arrows inside the extra D-pad can be moved anywhere on the canvas by the layout
    // editor. Offsets stay raw; the block surface grows around them so moved arrows
    // remain fully touchable at runtime.
    fun dpadClusterDirectionOffsets(): Map<OverlayDpadDirection, DpOffset> =
        OverlayDpadDirection.entries.associateWith { direction ->
            val controlId = when (direction) {
                OverlayDpadDirection.Up -> "dpad_up"
                OverlayDpadDirection.Down -> "dpad_down"
                OverlayDpadDirection.Left -> "dpad_left"
                OverlayDpadDirection.Right -> "dpad_right"
            }
            val controlLayout = layoutFor(controlId)
            DpOffset(
                x = pxToDp(controlLayout.offset.first),
                y = pxToDp(controlLayout.offset.second)
            )
        }

    val extraDpadBaseY = primaryTop + (primaryExtent - extraDpadSize) / 2f
    val dpadClusterOffsets = dpadClusterDirectionOffsets()
    val dpadCluster = OverlayCanvasDpadClusterSpec(
        id = "dpad_cluster",
        size = extraDpadSize,
        baseX = dpadClusterLeft,
        baseY = extraDpadBaseY,
        x = dpadClusterLeft + pxToDp(extraDpadLayout.offset.first),
        y = extraDpadBaseY + pxToDp(extraDpadLayout.offset.second),
        opacity = extraDpadLayout.opacity,
        visible = extraDpadLayout.visible,
        directionOffsets = dpadClusterOffsets,
        surface = overlayDpadClusterSurface(extraDpadSize, dpadClusterOffsets)
    )

    val actionClusterLeft = canvasWidth - edgePadEnd - actionClusterExtent + actionAdjustment.first
    val actionClusterTop = primaryTop + (primaryExtent - actionClusterExtent) / 2f + actionAdjustment.second
    val actionButtons = listOf(
        buttonSpec(
            id = "x",
            width = actionButtonSize,
            height = actionButtonSize,
            baseX = actionClusterLeft + actionCenterOffset,
            baseY = actionClusterTop,
            shape = CircleShape,
            visible = true
        ),
        buttonSpec(
            id = "b",
            width = actionButtonSize,
            height = actionButtonSize,
            baseX = actionClusterLeft + actionCenterOffset,
            baseY = actionClusterTop + actionStep,
            shape = CircleShape,
            visible = true
        ),
        buttonSpec(
            id = "y",
            width = actionButtonSize,
            height = actionButtonSize,
            baseX = actionClusterLeft,
            baseY = actionClusterTop + actionCenterOffset,
            shape = CircleShape,
            visible = true
        ),
        buttonSpec(
            id = "a",
            width = actionButtonSize,
            height = actionButtonSize,
            baseX = actionClusterLeft + actionStep,
            baseY = actionClusterTop + actionCenterOffset,
            shape = CircleShape,
            visible = true
        )
    )

    val centerAnchorX = (horizontalSafeInset + canvasWidth - horizontalSafeInset) / 2f + centerAdjustment.first

    val selectLayout = layoutFor("select")
    val homeLayout = layoutFor("home").let { if (dsMode) it.copy(visible = false) else it }
    val touchLayout = layoutFor("touch").let { if (dsMode) it.copy(visible = false) else it }
    val startLayout = layoutFor("start")
    val leftClickLayout = layoutFor("l3")
    val rightClickLayout = layoutFor("r3")
    val micLayout = layoutFor("mic")
    val selectWidth = wideCenterW * (selectLayout.scale / 100f)
    val homeSize = centerH * (homeLayout.scale / 100f)
    val touchSize = centerH * (touchLayout.scale / 100f)
    val leftClickSize = centerH * (leftClickLayout.scale / 100f)
    val rightClickSize = centerH * (rightClickLayout.scale / 100f)
    val micSize = centerH * (micLayout.scale / 100f)
    val startWidth = wideCenterW * (startLayout.scale / 100f)
    val coreCenterItems = buildList {
        if (leftClickLayout.visible) add("l3" to leftClickSize)
        if (selectLayout.visible) add("select" to selectWidth)
        if (homeLayout.visible) add("home" to homeSize)
        if (touchLayout.visible) add("touch" to touchSize)
        if (startLayout.visible) add("start" to startWidth)
        if (rightClickLayout.visible) add("r3" to rightClickSize)
        if (micLayout.visible) add("mic" to micSize)
    }
    val coreCenterWidths = coreCenterItems.map { it.second }

    fun centerNudgeX(id: String): Dp = when (id) {
        "select" -> OverlayCenterSelectOpticalNudgeX
        "start" -> OverlayCenterStartOpticalNudgeX
        else -> 0.dp
    }

    fun centerNudgeY(@Suppress("UNUSED_PARAMETER") id: String): Dp = 0.dp

    fun coreCenterBaseX(id: String): Dp? {
        val index = coreCenterItems.indexOfFirst { it.first == id }
        return if (index >= 0) {
            centerAnchorX + overlayInlineGroupOffset(coreCenterWidths, centerInlineGap, index) + centerNudgeX(id)
        } else {
            null
        }
    }

    // Two screens one above the other, as high as the canvas: a touchscreen of 4:3 takes the lower half.
    val touchscreenLeft = (canvasWidth - canvasHeight * (2f / 3f)) / 2f

    val fallbackCoreWidths = listOf(selectWidth, homeSize, touchSize, startWidth)

    val coreCenterExtent = coreCenterWidths.fold(0.dp) { sum, width -> sum + width } +
        centerInlineGap * (coreCenterWidths.size - 1).coerceAtLeast(0).toFloat()

    fun fallbackCenterX(id: String): Dp {
        return when (id) {
            "select" -> centerAnchorX + overlayInlineGroupOffset(fallbackCoreWidths, centerInlineGap, 0) + OverlayCenterSelectOpticalNudgeX
            "home" -> centerAnchorX + overlayInlineGroupOffset(fallbackCoreWidths, centerInlineGap, 1)
            "touch" -> centerAnchorX + overlayInlineGroupOffset(fallbackCoreWidths, centerInlineGap, 2)
            "start" -> centerAnchorX + overlayInlineGroupOffset(fallbackCoreWidths, centerInlineGap, 3) + OverlayCenterStartOpticalNudgeX
            // Hidden buttons that the editor still shows stand beside the row, not on top of it.
            "l3" -> centerAnchorX - coreCenterExtent / 2f - centerInlineGap - leftClickSize
            "r3" -> centerAnchorX + coreCenterExtent / 2f + centerInlineGap
            "mic" -> centerAnchorX + coreCenterExtent / 2f + centerInlineGap +
                if (rightClickLayout.visible) 0.dp else rightClickSize + centerInlineGap
            else -> centerAnchorX
        }
    }

    fun centerButtonSpec(
        id: String,
        width: Dp,
        height: Dp,
        visible: Boolean,
        shape: Shape
    ): OverlayCanvasButtonSpec {
        val layout = layoutFor(id)
        val baseX = when {
            // A finger in the middle of the screen is for the game.
            touchscreenInMiddle && dsMode && id == "select" ->
                minOf(edgePadStart + dpadClusterExtent, touchscreenLeft - width) + centerAdjustment.first
            touchscreenInMiddle && dsMode && id == "start" ->
                maxOf(canvasWidth - edgePadEnd - actionClusterExtent - width, canvasWidth - touchscreenLeft) + centerAdjustment.first
            touchscreenInMiddle && !dsMode -> centerAdjustment.first + when (id) {
                "select" -> touchscreenLeft - width - if (homeLayout.visible) homeSize + centerInlineGap else 0.dp
                "home" -> touchscreenLeft - width
                "touch" -> canvasWidth - touchscreenLeft
                else -> canvasWidth - touchscreenLeft + if (touchLayout.visible) touchSize + centerInlineGap else 0.dp
            }
            else -> coreCenterBaseX(id) ?: fallbackCenterX(id)
        }
        val baseY = centerBaseY + centerNudgeY(id)
        return OverlayCanvasButtonSpec(
            id = id,
            drawableRes = requireNotNull(overlayDrawableForControl(id)),
            width = width,
            height = height,
            baseX = baseX,
            baseY = baseY,
            x = baseX + pxToDp(layout.offset.first),
            y = baseY + pxToDp(layout.offset.second),
            shape = shape,
            opacity = layout.opacity,
            visible = visible && layout.visible
        )
    }

    val centerButtons = listOf(
        centerButtonSpec(
            id = "select",
            width = selectWidth,
            height = centerH * (selectLayout.scale / 100f),
            visible = previewMode || selectLayout.visible,
            shape = RoundedCornerShape(8.dp)
        ),
        centerButtonSpec(
            id = "home",
            width = homeSize,
            height = homeSize,
            visible = previewMode || homeLayout.visible,
            shape = CircleShape
        ),
        centerButtonSpec(
            id = "touch",
            width = touchSize,
            height = touchSize,
            visible = previewMode || touchLayout.visible,
            shape = CircleShape
        ),
        centerButtonSpec(
            id = "start",
            width = startWidth,
            height = centerH * (startLayout.scale / 100f),
            visible = previewMode || startLayout.visible,
            shape = RoundedCornerShape(8.dp)
        ),
        centerButtonSpec("l3", leftClickSize, leftClickSize, previewMode || leftClickLayout.visible, CircleShape),
        centerButtonSpec("r3", rightClickSize, rightClickSize, previewMode || rightClickLayout.visible, CircleShape),
        centerButtonSpec("mic", micSize, micSize, previewMode || micLayout.visible, CircleShape)
    )

    val rightStickSize = analogSize * (rightStickLayout.scale / (stickScaleFactor * 100f).coerceAtLeast(1f))
    val rightStickPanelWidth = if (rightStickLayout.surfaceOnly) {
        rightStickSize * (rightStickLayout.widthScale / 100f).coerceAtLeast(1f)
    } else {
        rightStickSize
    }
    val rightStickGap = primaryControlGap
    val horizontalRightStick = isLandscape
    val defaultRightStickPanelX = if (horizontalRightStick) {
        actionClusterLeft - rightStickGap - rightStickPanelWidth
    } else {
        actionClusterLeft + (actionClusterExtent - rightStickPanelWidth) / 2f
    }
    val defaultRightStickBaseX = defaultRightStickPanelX + (rightStickPanelWidth - rightStickSize) / 2f
    val defaultRightStickBaseY = if (horizontalRightStick) {
        primaryTop + primaryExtent - rightStickSize
    } else {
        primaryTop - rightStickGap - rightStickSize
    }
    val rightStickBaseX = defaultRightStickBaseX + rightStickAdjustment.first
    val rightStickBaseY = defaultRightStickBaseY + rightStickAdjustment.second
    val rightStick = OverlayCanvasStickSpec(
        id = "right_stick",
        size = rightStickSize,
        widthScale = rightStickLayout.widthScale,
        baseX = rightStickBaseX,
        baseY = rightStickBaseY,
        x = rightStickBaseX + pxToDp(rightStickLayout.offset.first),
        y = rightStickBaseY + pxToDp(rightStickLayout.offset.second),
        opacity = rightStickLayout.opacity,
        visible = rightStickLayout.visible
    )

    // Dedicated toggle D-pad: it replaces whichever stick the on-screen toggle targets.
    // It shares the stick's position and size, so switching between the stick and the
    // D-pad in-game never teleports the control to its default slot. Moving the stick in
    // the layout editor therefore moves both, and users only maintain one position.
    val toggleDpadLayout = layoutFor("dpad_toggle")
    val toggleDpadTargetStick = if (
        AppPreferences.normalizeStickToggleTarget(stickToggleTarget) == AppPreferences.STICK_TOGGLE_LEFT
    ) {
        leftStick
    } else {
        rightStick
    }
    val toggleDpad = OverlayCanvasDpadClusterSpec(
        id = "dpad_toggle",
        size = toggleDpadTargetStick.size,
        baseX = toggleDpadTargetStick.x,
        baseY = toggleDpadTargetStick.y,
        x = toggleDpadTargetStick.x,
        y = toggleDpadTargetStick.y,
        opacity = toggleDpadLayout.opacity,
        visible = !dsMode && toggleDpadLayout.visible,
        replacesStickId = toggleDpadTargetStick.id
    )

    return OverlayCanvasLayout(
        leftShoulders = leftShoulders.filter { consolePolicy.supportsControl(it.id) && (!dsMode || it.id == "l") },
        rightShoulders = rightShoulders.filter { consolePolicy.supportsControl(it.id) },
        dpadButtons = dpadButtons.filter { consolePolicy.supportsControl(it.id) && if (dsMode) it.visible else previewMode || it.visible },
        dpadCluster = if (dsMode) null else dpadCluster.takeIf { previewMode || it.visible },
        actionButtons = actionButtons.filter { consolePolicy.supportsControl(it.id) },
        centerButtons = if (dsMode) {
            centerButtons.filter { it.id == "select" || it.id == "start" }
        } else {
            centerButtons.filter { consolePolicy.supportsControl(it.id) && (previewMode || it.visible) }
        },
        leftStick = if (dsMode || !consolePolicy.leftAnalog) null else leftStick.takeIf { previewMode || it.visible },
        rightStick = if (dsMode || !consolePolicy.rightAnalog) null else rightStick.takeIf { previewMode || it.visible },
        toggleDpad = if (dsMode || !consolePolicy.supportsControl("dpad_toggle")) null else toggleDpad.takeIf { it.visible }
    )
}
