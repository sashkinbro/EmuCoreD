// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.files

import android.content.Context
import androidx.annotation.StringRes
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Code
import androidx.compose.material.icons.rounded.Description
import androidx.compose.material.icons.rounded.History
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.SportsEsports
import androidx.compose.material.icons.rounded.Texture
import androidx.compose.ui.graphics.vector.ImageVector
import com.sbro.emucored.R
import com.sbro.emucored.core.CoreFolders
import com.sbro.emucored.core.EmulatorStorage
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.files.AppFileStore
import java.io.File

/** A folder of the app that the file manager calls by what it is for. */
internal class AppFilePlace(
    val folder: File,
    @param:StringRes val title: Int,
    val icon: ImageVector,
    /** Written by the app itself: the user can look and copy, nothing more. */
    val service: Boolean = false
)

/** The app's own folders that the file manager opens. */
internal class AppFilePlaces(
    /** What the first page shows after the places: the rest of this folder. New files on that page go here. */
    val root: File,
    val places: List<AppFilePlace>,
    /** More folders that have to stay where they are. */
    fixed: List<File> = emptyList()
) {
    val store = AppFileStore(
        roots = listOf(root) + places.map { it.folder },
        fixed = places.map { it.folder } + fixed,
        readOnly = places.filter { it.service }.map { it.folder }
    )

    fun placeOf(folder: File): AppFilePlace? = places.find { it.folder == folder }

    companion object {
        fun of(context: Context): AppFilePlaces {
            val path = AppPreferences(context).getEmulatorDataPathSync()
            val root = EmulatorStorage.dataRoot(context, path)
            val consoles = File(context.filesDir, "consoles")
            // Settings, lists and caches that the app and the core write themselves.
            val service = listOf("app-state", "inis", "cache", "resources").map { File(root, it) }.filter(File::isDirectory)
            return AppFilePlaces(
                root,
                listOf(
                    AppFilePlace(EmulatorStorage.coreUserDir(context), R.string.profile_platform_3ds, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(context.filesDir, "ds"), R.string.profile_platform_ds, Icons.Rounded.SportsEsports),
                    AppFilePlace(CoreFolders.gcWii(context.filesDir), R.string.files_place_gcwii, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "wiiu"), R.string.console_wiiu, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "n64"), R.string.console_n64, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "gba"), R.string.console_gba, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "gbc"), R.string.console_gbc, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "gb"), R.string.console_gb, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "snes"), R.string.console_snes, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "nes"), R.string.console_nes, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "vb"), R.string.console_vb, Icons.Rounded.SportsEsports),
                    AppFilePlace(File(consoles, "states"), R.string.files_place_other_states, Icons.Rounded.History),
                    AppFilePlace(EmulatorStorage.texturesDir(context, path), R.string.files_place_n3ds_textures, Icons.Rounded.Texture),
                    AppFilePlace(EmulatorStorage.cheatsDir(context, path), R.string.files_place_n3ds_cheats, Icons.Rounded.Code),
                    AppFilePlace(EmulatorStorage.logDir(context, path), R.string.files_place_logs, Icons.Rounded.Description)
                ) + service.map { AppFilePlace(it, R.string.files_place_service, Icons.Rounded.Lock, service = true) },
                fixed = listOf(
                    EmulatorStorage.memoryCardsDir(context, path), File(root, "sstates"), EmulatorStorage.saveStatesDir(context, path),
                    EmulatorStorage.sdmcDir(context, path), EmulatorStorage.nandDir(context, path), EmulatorStorage.sysDataDir(context, path)
                )
            )
        }
    }
}
