// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

/**
 * Help previews for options that got their help text later (App side): theme, language,
 * background / side-artwork shading, app sound volume (ExtraAppPreviewsUi.kt), RetroAchievements
 * (ExtraAppPreviewsRa.kt), show controls and auto save
 * (ExtraAppPreviewsMisc.kt). Shared drawing lives in ExtraAppPreviewsKit.kt.
 */
internal val extraAppPreviews: List<Pair<Int, CustomPreview>> by lazy {
    extraAppUiEntries + extraAppRaEntries + extraAppMiscEntries
}
