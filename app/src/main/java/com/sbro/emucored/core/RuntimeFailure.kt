// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later


package com.sbro.emucored.core

/** Host diagnostic, retained until explicit shutdown or the next session. */
data class RuntimeFailure(
    val detail: String,
    /** The game never started: the image is the first thing to check, not the running session. */
    val atLaunch: Boolean = false
)
