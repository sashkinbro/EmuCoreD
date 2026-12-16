package com.sbro.emucored.ui.settings

import com.sbro.emucored.ui.common.FadingLazyRow
import android.widget.Toast
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.items
import com.sbro.emucored.ui.theme.style.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.sbro.emucored.R
import com.sbro.emucored.core.LocalTvUiEnvironment
import com.sbro.emucored.ui.common.SettingHelpButton
import com.sbro.emucored.ui.common.premiumFilterChipColors
import com.sbro.emucored.ui.common.tvFocusGroup
import com.sbro.emucored.ui.common.tvGamepadFocusableCard
import com.sbro.emucored.ui.theme.neon.neonChipShape

/**
 * Standard overlay buttons that can be switched to tap-to-hold. The ids match
 * the touch overlay specs handled in EmulationScreen; the sticks and the D-pad
 * stay on their normal press-and-hold behaviour.
 */
internal val STICKY_BUTTON_IDS = listOf(
    "l", "r", "zl", "zr",
    "a", "b", "x", "y",
    "select", "start"
)

@Composable
private fun stickyButtonLabel(id: String): String = stringResource(
    when (id) {
        "l" -> R.string.settings_gamepad_action_l
        "r" -> R.string.settings_gamepad_action_r
        "zl" -> R.string.settings_gamepad_action_zl
        "zr" -> R.string.settings_gamepad_action_zr
        "a" -> R.string.settings_gamepad_action_a
        "b" -> R.string.settings_gamepad_action_b
        "x" -> R.string.settings_gamepad_action_x
        "y" -> R.string.settings_gamepad_action_y
        "select" -> R.string.settings_gamepad_action_select
        else -> R.string.settings_gamepad_action_start
    }
)

@Composable
internal fun StickyButtonsSelector(
    selected: Set<String>,
    onSelectionChange: (Set<String>) -> Unit,
    modifier: Modifier = Modifier,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    val context = LocalContext.current
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val titleFocusRequester = remember { FocusRequester() }
    val helpFocusRequester = remember { FocusRequester() }
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)
    Column(modifier = modifier, verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(
            modifier = Modifier
                .padding(horizontal = 16.dp)
                .then(
                    if (tvUiEnabled && helpText != null) {
                        Modifier
                            .focusRequester(titleFocusRequester)
                            .focusProperties { right = helpFocusRequester }
                    } else {
                        Modifier
                    }
                )
                .combinedClickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {},
                    onLongClick = onResetToDefault?.let { reset ->
                        {
                            reset()
                            Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                        }
                    }
                ),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(2.dp)
            ) {
                Text(
                    text = stringResource(R.string.settings_sticky_buttons),
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Medium),
                    color = MaterialTheme.colorScheme.onSurface
                )
                Text(
                    text = stringResource(R.string.settings_sticky_buttons_desc),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            helpText?.let {
                SettingHelpButton(
                    title = stringResource(R.string.settings_sticky_buttons),
                    description = it,
                    focusRequester = helpFocusRequester,
                    returnFocusRequester = titleFocusRequester
                )
            }
        }
        FadingLazyRow(
            modifier = Modifier
                .fillMaxWidth()
                .tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(STICKY_BUTTON_IDS) { id ->
                val chipInteractionSource = remember { MutableInteractionSource() }
                FilterChip(
                    modifier = Modifier.tvGamepadFocusableCard(
                        shape = neonChipShape(),
                        interactionSource = chipInteractionSource,
                        addFocusTarget = false
                    ),
                    shape = neonChipShape(),
                    selected = id in selected,
                    onClick = {
                        onSelectionChange(if (id in selected) selected - id else selected + id)
                    },
                    interactionSource = chipInteractionSource,
                    colors = premiumFilterChipColors(),
                    label = { Text(text = stickyButtonLabel(id)) }
                )
            }
        }
    }
}
