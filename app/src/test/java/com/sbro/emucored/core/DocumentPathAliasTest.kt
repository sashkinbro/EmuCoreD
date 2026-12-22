package com.sbro.emucored.core

import org.junit.Assert.assertEquals
import org.junit.Test

class DocumentPathAliasTest {
    private fun real(path: String) = DocumentPathResolver.withoutStorageAlias(path, "/storage/emulated/0")

    @Test
    fun `short names of the main storage lead to its real path`() {
        for (alias in listOf("/sdcard", "/mnt/sdcard", "/storage/self/primary")) {
            assertEquals("/storage/emulated/0/Nintendo/a.nds", real("$alias/Nintendo/a.nds"))
            assertEquals("/storage/emulated/0", real(alias))
        }
    }

    @Test
    fun `other paths stay as they are`() {
        for (path in listOf("/storage/emulated/0/Nintendo/a.nds", "/storage/1234-ABCD/a.nds", "/sdcard2/a.nds")) {
            assertEquals(path, real(path))
        }
    }
}
