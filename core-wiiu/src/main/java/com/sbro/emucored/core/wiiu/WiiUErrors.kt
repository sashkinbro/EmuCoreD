// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

/** Every reason with which a start fails or a game ends. */
object WiiUErrors {
    /** A disc image (WUD, WUX) needs its key as a line in keys.txt. */
    const val MISSING_DISC_KEY = "wiiu_missing_disc_key"
    /** An installed title (title.tmd) without its title.tik. */
    const val NO_TICKET = "wiiu_no_ticket"
    /** An installed title needs otp.bin of the user's own console. */
    const val MISSING_COMMON_KEY = "wiiu_missing_common_key"
    /** An update or add-on was opened, the game itself is not there. */
    const val BASE_FILES_MISSING = "wiiu_base_files_missing"
    const val BAD_GAME_FILES = "wiiu_bad_game_files"
    const val UNKNOWN_FORMAT = "wiiu_unknown_format"
    const val FILE_UNREADABLE = "wiiu_file_unreadable"
    const val VULKAN_UNAVAILABLE = "wiiu_vulkan_unavailable"
    /** The driver lacks something the core cannot do without. */
    const val VULKAN_UNSUPPORTED = "wiiu_vulkan_unsupported"
    const val INITIALIZATION_FAILED = "wiiu_initialization_failed"
    const val NATIVE_UNAVAILABLE = "wiiu_native_unavailable"
    const val SESSION_BUSY = "wiiu_session_busy"
    const val START_CANCELLED = "wiiu_start_cancelled"
    const val START_TIMEOUT = "wiiu_start_timeout"
    /** The core's process ended without being asked to. */
    const val PROCESS_DIED = "wiiu_process_died"
}
