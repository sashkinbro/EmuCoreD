package com.sbro.emucored.core.keys

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** Works with made-up keys only: the real ones have no place in the project, tests included. */
class KeyFormatsTest {
    private val a = "00112233445566778899aabbccddeeff"

    @Test fun bothKindsOfKeyListAreRead() {
        val plain = N3dsKeys.parse("\uFEFF# mine\r\nslot0x2ckeyx=${a.uppercase()}\r\ncommon0 = $a # note\nslot0x18KeyX=${a}00\nnonsense\n")
        assertEquals(mapOf("AES:slot0x2CKeyX" to a, "AES:common0" to a), plain)
        val sections = N3dsKeys.parse(":AES\nslot0x25KeyX=$a\n:RSA\nticketWrapMod=$a$a\n:ECC\nrootKXY=$a\n")
        assertEquals(mapOf("AES:slot0x25KeyX" to a, "RSA:ticketWrapMod" to a + a, "ECC:rootKXY" to a), sections)
        assertEquals(plain + sections, N3dsKeys.parse(N3dsKeys.format(plain + sections)))
    }

    @Test fun aKeyWithTheRightNameAndTheWrongValueIsRefused() {
        assertFalse(N3dsKeys.areGenuine(N3dsKeys.parse("slot0x2CKeyX=$a")))
        assertFalse(N3dsKeys.areGenuine(N3dsKeys.parse("common0=$a")))
        assertEquals(ConsoleKeyFiles.State.NONE, N3dsKeys.state(N3dsKeys.parse("slot0x2CKeyX=$a"), bootRom = false))
        assertEquals(ConsoleKeyFiles.State.PARTIAL, N3dsKeys.state(emptyMap(), bootRom = true))
        assertFalse(N3dsKeys.isBootRom(ByteArray(65536)))
    }

    @Test fun seedsOfTwoFilesAreJoined() {
        val seeds = listOf(0x0004000000033500L, 0x0004000000112233L).associateWith(::seed)
        val file = N3dsKeys.formatSeeds(seeds)
        assertEquals(16 + 64, file.size)
        assertEquals(seeds, N3dsKeys.seedsIn(file))
        assertArrayEquals(file, N3dsKeys.formatSeeds(N3dsKeys.seedsIn(file)!! + seeds))
        assertNull(N3dsKeys.seedsIn(ByteArray(1024)))
        assertNull(N3dsKeys.seedsIn(file.copyOf(40)))
    }

    private fun seed(title: Long) = (0 until 8).map { (title ushr (it * 8)).toByte() } + (1..24).map { it.toByte() }

    @Test fun anUnknownKeyIsNotAWiiKey() {
        assertTrue(WiiKeys.inFile("common=$a".toByteArray()).isEmpty())
        assertTrue(WiiKeys.inFile(ByteArray(1024) { it.toByte() }).isEmpty())
        assertFalse(WiiKeys.isConsoleDump(ByteArray(1024)))
        assertFalse(WiiKeys.isOne(a))
        assertEquals("common=$a\nsd=$a\n", WiiKeys.format(linkedMapOf("common" to a, "sd" to a)))
    }
}
