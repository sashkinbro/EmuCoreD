// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.emulation

import com.sbro.emucored.core.platform.ConsolePlatform

/** Labels follow the live owner, never the next game or a cached version. */
internal fun activePerformancePlatform(additional: ConsolePlatform?, dsActive: Boolean, n3dsActive: Boolean): ConsolePlatform? =
    additional ?: if (dsActive) ConsolePlatform.NDS else if (n3dsActive) ConsolePlatform.N3DS else null

internal fun performanceCoreHeader(appVersion: String, platform: ConsolePlatform?): String =
    "EmuCoreD $appVersion" + (if (platform != null) " | ECD" else "")
