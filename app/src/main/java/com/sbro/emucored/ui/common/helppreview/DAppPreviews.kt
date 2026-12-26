// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import com.sbro.emucored.R

/**
 * Help previews for EmuCoreD app options: the 3DS frame limit, target frame rate and rewind, the theme
 * manager and the library cover style. The drawers live in DAppPreviewsDraw.kt.
 */
internal val dAppPreviews: List<Pair<Int, CustomPreview>> by lazy {
    val offOn = R.string.help_preview_off to R.string.help_preview_on
    val side = PreviewLayout.SideBySide
    listOf(
        R.string.settings_frame_limit_desc to CustomPreview(dapFrameLimit, usesScene = true, labels = offOn),
        R.string.settings_target_fps_desc to CustomPreview(dapTargetFps, usesScene = true, layout = side, labelText = PreviewLabelText {
            it.getString(R.string.settings_aspect_ratio_auto) to "50 Hz · 60 Hz"
        }),
        R.string.core_option_help_rewind to CustomPreview(dapRewind, usesScene = true, layout = side, labels = offOn),
        R.string.settings_theme_manager_desc to CustomPreview(dapThemeManager, layout = side,
            labels = R.string.theme_manager_editing to R.string.theme_manager_live_preview),
        R.string.legacy_help_cover_style to CustomPreview(dapCoverStyle, layout = side, labelText = PreviewLabelText {
            it.getString(R.string.settings_cover_art_style_off) to
                it.getString(R.string.settings_cover_art_style_flat) + " · " + it.getString(R.string.settings_cover_art_style_3d)
        })
    )
}
