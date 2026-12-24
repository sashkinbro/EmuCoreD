// SPDX-FileCopyrightText: 2026 SBRO
// SPDX-License-Identifier: LicenseRef-EmuCoreD-Proprietary
package com.sbro.emucored.core

import org.junit.Assert.assertEquals
import org.junit.Test

class N3dsScreenLayoutOptionTest {
    @Test
    fun onlyLayoutsTheCoreCanDrawAreOffered() {
        val values = requireNotNull(N3dsCoreOptions.option("layout_option")).choices.map { it.value }
        assertEquals(listOf("0", "1", "2", "3", "4"), values)
    }

    @Test
    fun aStoredHybridOfAnOlderVersionBecomesTheRealHybrid() {
        assertEquals("4", N3dsCoreOptions.currentValue("layout_option", "5"))
        assertEquals("4", N3dsCoreOptions.currentValue("layout_option", "6"))
        assertEquals("3", N3dsCoreOptions.currentValue("layout_option", "3"))
        assertEquals("5", N3dsCoreOptions.currentValue("texture_filter", "5"))
    }
}
