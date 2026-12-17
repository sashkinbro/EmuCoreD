package com.sbro.emucored.data

import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SettingsResetKeepsSetupTest {
    @Test
    fun setupAndNoticesSurviveTheResetButSettingsDoNot() {
        assertTrue(AppPreferences.survivesSettingsReset(booleanPreferencesKey("onboarding_completed")))
        assertTrue(AppPreferences.survivesSettingsReset(stringPreferencesKey("game_paths")))
        assertTrue(AppPreferences.survivesSettingsReset(stringPreferencesKey("emulator_data_path")))
        assertTrue(AppPreferences.survivesSettingsReset(booleanPreferencesKey("mediatek_settings_notice_shown")))
        assertFalse(AppPreferences.survivesSettingsReset(intPreferencesKey("theme_mode")))
        assertFalse(AppPreferences.survivesSettingsReset(intPreferencesKey("renderer")))
        assertFalse(AppPreferences.survivesSettingsReset(stringPreferencesKey("game_menu_motion")))
    }
}
