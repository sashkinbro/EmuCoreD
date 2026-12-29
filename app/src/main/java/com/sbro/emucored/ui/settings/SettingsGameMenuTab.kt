// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.EmojiEvents
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.Gradient
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.KeyboardArrowUp
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material.icons.rounded.SettingsSuggest
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.Wallpaper
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucored.R
import com.sbro.emucored.core.PlatformUiCapabilities
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.data.GameMenuLayoutStyle
import com.sbro.emucored.data.GameMenuSectionId
import com.sbro.emucored.data.GameMenuTabId
import com.sbro.emucored.data.GamePlatform
import com.sbro.emucored.ui.common.FadingLazyRow
import com.sbro.emucored.ui.common.tvFocusGroup
import com.sbro.emucored.ui.common.tvReadable
import com.sbro.emucored.ui.theme.neon.neonShape
import com.sbro.emucored.ui.theme.style.IconButton
import com.sbro.emucored.ui.theme.style.Surface
import com.sbro.emucored.ui.theme.style.Switch

internal fun LazyListScope.gameMenuTab(uiState: SettingsUiState, platform: ConsolePlatform, viewModel: SettingsViewModel) {
    val capabilities = PlatformUiCapabilities.forGame(null, GamePlatform.valueOf(platform.name))
    val supportedTabs = uiState.gameMenuTabOrder.filter(capabilities::supportsGameMenuTab)
    settingsPart("game-menu-preview") { GameMenuPreviewSection(uiState, supportedTabs, viewModel) }
    settingsPart("game-menu-tabs") { GameMenuTabsSection(uiState, supportedTabs, viewModel) }
    supportedTabs.forEach { tab ->
        settingsPart("game-menu-tab-${tab.name}") { GameMenuTabContentSection(uiState, tab, capabilities, viewModel) }
    }
    settingsPart("game-menu-reset") { GameMenuResetSection(viewModel) }
}

@Composable
private fun GameMenuPreviewSection(uiState: SettingsUiState, supportedTabs: List<GameMenuTabId>, viewModel: SettingsViewModel) {
    SettingsSection(title = stringResource(R.string.settings_game_menu_preview_section)) {
        SettingsInlineNote(stringResource(R.string.settings_game_menu_content_summary))
        GameMenuLayoutStylePicker(
            selected = uiState.gameMenuLayoutStyle,
            visibleTabs = supportedTabs.filterNot(uiState.hiddenGameMenuTabs::contains),
            onSelect = viewModel::setGameMenuLayoutStyle
        )
        GameMenuMotionPicker()
        if (touchSettingsShown()) GameMenuEdgeHandleToggle()
    }
}

@Composable
private fun GameMenuTabsSection(uiState: SettingsUiState, supportedTabs: List<GameMenuTabId>, viewModel: SettingsViewModel) {
    SettingsSection(title = stringResource(R.string.settings_game_menu_tabs_section)) {
        supportedTabs.forEachIndexed { index, tab ->
            GameMenuEditorRow(
                icon = gameMenuTabIcon(tab),
                title = gameMenuTabLabel(tab),
                visible = tab !in uiState.hiddenGameMenuTabs,
                required = tab == GameMenuTabId.SESSION,
                canMoveUp = index > 0,
                canMoveDown = index < supportedTabs.lastIndex,
                onVisibleChange = { viewModel.setGameMenuTabVisible(tab, it) },
                onMoveUp = { supportedTabs.getOrNull(index - 1)?.let {
                    viewModel.moveGameMenuTab(tab, uiState.gameMenuTabOrder.indexOf(it) - uiState.gameMenuTabOrder.indexOf(tab))
                } },
                onMoveDown = { supportedTabs.getOrNull(index + 1)?.let {
                    viewModel.moveGameMenuTab(tab, uiState.gameMenuTabOrder.indexOf(it) - uiState.gameMenuTabOrder.indexOf(tab))
                } }
            )
        }
    }
}

@Composable
private fun GameMenuTabContentSection(
    uiState: SettingsUiState,
    tab: GameMenuTabId,
    capabilities: PlatformUiCapabilities,
    viewModel: SettingsViewModel
) {
    val allSections = uiState.gameMenuSectionOrder.filter { it.tab == tab }
    val sections = allSections.filter(capabilities::supportsGameMenuSection)
    SettingsSection(
        title = stringResource(
            R.string.settings_game_menu_tab_content_format,
            gameMenuTabLabel(tab)
        )
    ) {
        sections.forEachIndexed { index, section ->
            GameMenuSectionRow(
                title = gameMenuSectionLabel(section),
                visible = section !in uiState.hiddenGameMenuSections,
                canMoveUp = index > 0,
                canMoveDown = index < sections.lastIndex,
                onVisibleChange = { viewModel.setGameMenuSectionVisible(section, it) },
                onMoveUp = { sections.getOrNull(index - 1)?.let {
                    viewModel.moveGameMenuSection(section, allSections.indexOf(it) - allSections.indexOf(section))
                } },
                onMoveDown = { sections.getOrNull(index + 1)?.let {
                    viewModel.moveGameMenuSection(section, allSections.indexOf(it) - allSections.indexOf(section))
                } }
            )
        }
        if (tab == GameMenuTabId.SESSION) {
            SettingsInlineNote(stringResource(R.string.settings_game_menu_session_safety_note))
        }
    }
}

@Composable
private fun GameMenuResetSection(viewModel: SettingsViewModel) {
    SettingsSection(title = stringResource(R.string.settings_game_menu_reset_section)) {
        SettingsItem(
            icon = Icons.Rounded.Restore,
            label = stringResource(R.string.settings_game_menu_reset),
            value = stringResource(R.string.settings_game_menu_full_reset_desc),
            onClick = viewModel::resetGameMenuCustomization
        )
    }
}

@Composable
private fun GameMenuLayoutStylePicker(
    selected: GameMenuLayoutStyle,
    visibleTabs: List<GameMenuTabId>,
    onSelect: (GameMenuLayoutStyle) -> Unit
) {
    Text(
        text = stringResource(R.string.settings_game_menu_layout_section),
        modifier = Modifier.padding(horizontal = 20.dp, vertical = 4.dp),
        style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
        color = MaterialTheme.colorScheme.primary
    )
    FadingLazyRow(
        modifier = Modifier
            .fillMaxWidth()
            .tvFocusGroup(),
        contentPadding = PaddingValues(horizontal = 16.dp, vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        items(GameMenuLayoutStyle.entries, key = { it.name }) { style ->
            VisualStylePreviewCard(
                title = gameMenuLayoutStyleLabel(style),
                selected = selected == style,
                onClick = { onSelect(style) }
            ) {
                GameMenuLayoutMiniature(style = style, tabCount = visibleTabs.size.coerceAtLeast(1))
            }
        }
    }
    SettingsInlineNote(stringResource(R.string.settings_game_menu_layout_help))
}

@Composable
internal fun GameMenuEditorRow(
    icon: ImageVector,
    title: String,
    visible: Boolean,
    required: Boolean,
    canMoveUp: Boolean,
    canMoveDown: Boolean,
    onVisibleChange: (Boolean) -> Unit,
    onMoveUp: () -> Unit,
    onMoveDown: () -> Unit,
    switchEnabled: Boolean = true
) {
    Surface(
        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.32f)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(icon, null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(22.dp))
            Text(title, modifier = Modifier.weight(1f).padding(start = 12.dp), style = MaterialTheme.typography.bodyLarge)
            IconButton(onClick = onMoveUp, enabled = canMoveUp) { Icon(Icons.Rounded.KeyboardArrowUp, null) }
            IconButton(onClick = onMoveDown, enabled = canMoveDown) { Icon(Icons.Rounded.KeyboardArrowDown, null) }
            if (required) {
                Icon(Icons.Rounded.Lock, stringResource(R.string.settings_game_menu_required), modifier = Modifier.padding(12.dp).size(20.dp))
            } else {
                Switch(checked = visible, onCheckedChange = onVisibleChange, enabled = switchEnabled)
            }
        }
    }
}

@Composable
private fun GameMenuSectionRow(
    title: String,
    visible: Boolean,
    canMoveUp: Boolean,
    canMoveDown: Boolean,
    onVisibleChange: (Boolean) -> Unit,
    onMoveUp: () -> Unit,
    onMoveDown: () -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp).tvReadable(neonShape(18.dp)),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.32f)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(title, modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
            IconButton(onClick = onMoveUp, enabled = canMoveUp) {
                Icon(Icons.Rounded.KeyboardArrowUp, null)
            }
            IconButton(onClick = onMoveDown, enabled = canMoveDown) {
                Icon(Icons.Rounded.KeyboardArrowDown, null)
            }
            Switch(checked = visible, onCheckedChange = onVisibleChange)
        }
    }
}

@Composable
private fun gameMenuTabLabel(tab: GameMenuTabId): String = when (tab) {
    GameMenuTabId.SESSION -> stringResource(R.string.emulation_session_tab)
    GameMenuTabId.CONTROLS -> stringResource(R.string.settings_controls_tab)
    GameMenuTabId.EMULATION -> stringResource(R.string.settings_emulation_tab)
    GameMenuTabId.CHEATS -> stringResource(R.string.emulation_cheats_title)
    GameMenuTabId.SHADERS -> stringResource(R.string.emulation_shaders_tab)
    GameMenuTabId.GRAPHICS -> stringResource(R.string.settings_graphics_tab)
    GameMenuTabId.ACHIEVEMENTS -> stringResource(R.string.achievements_title)
}

private fun gameMenuTabIcon(tab: GameMenuTabId): ImageVector = when (tab) {
    GameMenuTabId.SESSION -> Icons.Rounded.MoreVert
    GameMenuTabId.CONTROLS -> Icons.Rounded.Gamepad
    GameMenuTabId.EMULATION -> Icons.Rounded.SettingsSuggest
    GameMenuTabId.CHEATS -> Icons.Rounded.Star
    GameMenuTabId.SHADERS -> Icons.Rounded.Gradient
    GameMenuTabId.GRAPHICS -> Icons.Rounded.Wallpaper
    GameMenuTabId.ACHIEVEMENTS -> Icons.Rounded.EmojiEvents
}

@Composable
private fun gameMenuSectionLabel(section: GameMenuSectionId): String = when (section) {
    GameMenuSectionId.SAVE_STATES -> stringResource(R.string.settings_game_menu_section_save_states)
    GameMenuSectionId.AUTO_SAVE -> stringResource(R.string.settings_game_menu_section_auto_save)
    GameMenuSectionId.QUICK_ACTIONS -> stringResource(R.string.settings_game_menu_section_quick_actions)
    GameMenuSectionId.AUTOMATION -> stringResource(R.string.settings_game_menu_section_automation)
    GameMenuSectionId.GAME_PROFILE -> stringResource(R.string.settings_game_menu_section_game_profile)
    GameMenuSectionId.CONTROLS_GENERAL -> stringResource(R.string.settings_game_menu_section_controls_general)
    GameMenuSectionId.CONTROLS_TOUCH -> stringResource(R.string.settings_touch_controls_section)
    GameMenuSectionId.CONTROLS_GAMEPAD -> stringResource(R.string.settings_gamepad_controls_section)
    GameMenuSectionId.EMULATION_PERFORMANCE -> stringResource(R.string.emulation_performance_stats)
    GameMenuSectionId.EMULATION_SPEED -> stringResource(R.string.settings_speed_hacks)
    GameMenuSectionId.EMULATION_CPU -> stringResource(R.string.settings_core_cpu)
    GameMenuSectionId.EMULATION_AUDIO -> stringResource(R.string.settings_audio_tab)
    GameMenuSectionId.EMULATION_CHEATS -> stringResource(R.string.settings_enable_cheats)
    GameMenuSectionId.SHADERS_LIBRARY -> stringResource(R.string.settings_game_menu_section_shaders)
    GameMenuSectionId.GRAPHICS_DISPLAY -> stringResource(R.string.settings_game_menu_section_graphics_display)
    GameMenuSectionId.GRAPHICS_RENDERING -> stringResource(R.string.settings_rendering_section)
    GameMenuSectionId.GRAPHICS_SCREEN -> stringResource(R.string.emulation_screen_tab)
}
