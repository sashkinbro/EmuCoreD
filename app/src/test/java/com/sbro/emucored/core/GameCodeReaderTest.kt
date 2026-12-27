package com.sbro.emucored.core

import com.sbro.emucored.data.GamePlatform
import java.io.ByteArrayInputStream
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class GameCodeReaderTest {
    private fun rom(size: Int, vararg parts: Pair<Int, ByteArray>) = ByteArray(size).also { bytes ->
        parts.forEach { (at, data) -> data.copyInto(bytes, at) }
    }
    private fun bytes(vararg values: Int) = ByteArray(values.size) { values[it].toByte() }

    @Test fun gameBoyAdvance() {
        assertEquals("AGB-BPEE", GameCodeReader.cartridge(GamePlatform.GBA, rom(0x200, 0xAC to "BPEE".toByteArray(), 0xB2 to bytes(0x96))))
        assertNull(GameCodeReader.cartridge(GamePlatform.GBA, rom(0x200, 0xAC to "BPEE".toByteArray())))
        assertNull(GameCodeReader.cartridge(GamePlatform.GBA, ByteArray(16)))
    }

    @Test fun gameBoyHasOneOnlyLate() {
        val late = arrayOf(0x134 to "ZELDA NAYRUAZ8E".toByteArray(), 0x143 to bytes(0xC0), 0x14B to bytes(0x33))
        assertEquals("CGB-AZ8E", GameCodeReader.cartridge(GamePlatform.GBC, rom(0x200, *late)))
        assertNull(GameCodeReader.cartridge(GamePlatform.GB, rom(0x200, 0x134 to "SUPER MARIOLAND".toByteArray())))
    }

    @Test fun nintendo64InEveryByteOrder() {
        val z64 = rom(0x40, 0 to bytes(0x80, 0x37, 0x12, 0x40), 0x3B to "NGEE".toByteArray())
        for (order in listOf(0, 1, 3))
            assertEquals("NUS-NGEE", GameCodeReader.cartridge(GamePlatform.N64, ByteArray(0x40) { z64[it xor order] }))
        assertNull(GameCodeReader.cartridge(GamePlatform.N64, ByteArray(0x40)))
    }

    @Test fun superNintendoWithAndWithoutCopierHeader() {
        val sums = bytes(0x34, 0x12, 0xCB, 0xED)
        for (at in listOf(0x7FB0, 0xFFB0, 0x81B0, 0x101B0)) {
            val image = arrayOf(at + 2 to "AYLE".toByteArray(), at + 0x2A to bytes(0x33), at + 0x2C to sums)
            assertEquals("SNS-AYLE", GameCodeReader.cartridge(GamePlatform.SNES, rom(0x10200, *image)))
        }
        assertEquals("SNS-RI", GameCodeReader.cartridge(GamePlatform.SNES,
            rom(0x10200, 0x7FB2 to "RI  ".toByteArray(), 0x7FDA to bytes(0x33), 0x7FDC to sums)))
        assertNull(GameCodeReader.cartridge(GamePlatform.SNES, rom(0x10200, 0x7FB0 + 0x2C to sums)))
        assertNull(GameCodeReader.cartridge(GamePlatform.SNES, ByteArray(0x10200)))
    }

    @Test fun virtualBoyHeaderIsAtTheEndOfTheCartridge() {
        for (size in listOf(0x400, 0x20000)) {
            val game = rom(size, size - 0x220 to "INVENTED GAME       ".toByteArray(), size - 0x207 to "01VABE".toByteArray())
            assertEquals("VUE-VABE", GameCodeReader.cartridge(GamePlatform.VB, game))
            // Only the tail of the file is kept, however it is cut into reads.
            val tail = with(GameCodeReader) { SlowStream(game).readLast(0x220) }
            assertArrayEquals(game.copyOfRange(size - 0x220, size), tail)
            assertEquals("VUE-VABE", GameCodeReader.cartridge(GamePlatform.VB, tail))
        }
        assertNull(GameCodeReader.cartridge(GamePlatform.VB, rom(0x400, 0x400 - 0x205 to "ABCE".toByteArray())))
        assertNull(GameCodeReader.cartridge(GamePlatform.VB, ByteArray(0x400)))
        assertNull(GameCodeReader.cartridge(GamePlatform.VB, ByteArray(16)))
        assertEquals(16, with(GameCodeReader) { ByteArray(16).inputStream().readLast(0x220) }.size)
    }

    /** Gives fewer bytes than asked for, as a file from another app may. */
    private class SlowStream(bytes: ByteArray) : ByteArrayInputStream(bytes) {
        override fun read(b: ByteArray): Int = read(b, 0, minOf(b.size, 777))
    }

    @Test fun nesHasNone() = assertNull(GameCodeReader.cartridge(GamePlatform.NES, ByteArray(0x200)))
}
