package com.sbro.emucored.data

import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import org.junit.Assert.*
import org.junit.Test

class ConsoleSaveStateIntegrityTest {
    @Test fun hexadecimalThreeDsTitleIdsAreNotRewrittenAsDiscSerials() {
        assertEquals("0004000ABCD12345", parseExternalSaveStateName("0004000ABCD12345.01.cst")?.serial)
    }
    @Test fun frameEnvelopeRejectsTruncationCorruptionAndTrailingBytes() {
        val directory = Files.createTempDirectory("core-state-integrity").toFile()
        try {
            val file = File(directory, "state.ecs")
            val payload = ByteArray(128) { it.toByte() }
            var checksum = 1469598103934665603L
            payload.forEach { checksum = (checksum xor (it.toLong() and 255)) * 1099511628211L }
            val header = ByteBuffer.allocate(32).order(ByteOrder.LITTLE_ENDIAN)
                .putLong(0x3145544154534345).putLong(42).putLong(checksum).putLong(payload.size.toLong()).array()
            val state = header + payload
            file.writeBytes(state)
            assertTrue(SaveStateFileIntegrity.validate(file, GamePlatform.GBA))
            file.writeBytes(state.copyOf(state.size - 1))
            assertFalse(SaveStateFileIntegrity.validate(file, GamePlatform.GBA))
            file.writeBytes(state + byteArrayOf(0))
            assertFalse(SaveStateFileIntegrity.validate(file, GamePlatform.GBA))
            file.writeBytes(state.copyOf().also { it[it.lastIndex] = (it.last().toInt() xor 1).toByte() })
            assertFalse(SaveStateFileIntegrity.validate(file, GamePlatform.GBA))
        } finally { directory.deleteRecursively() }
    }

    @Test fun stateHashMatchesTheOneTheCoresWrite() {
        // Values worked out apart from this code, by the same rule as hashState in android_output.h.
        val expected = mapOf(0 to -9083945267949616681L, 5 to -2368613621061023711L, 32 to 6748481422134962647L,
            100 to -4707893471835605763L, 131072 to 8142364067746479018L, 300007 to -6862363926863066188L)
        expected.forEach { (size, hash) ->
            val bytes = ByteArray(size) { (it * 7 + it / 251).toByte() }
            assertEquals("$size bytes", hash, SaveStateFileIntegrity.hashState(bytes.inputStream()))
        }
    }

    @Test fun currentEnvelopeIsAcceptedAndADamagedOneIsNot() {
        val file = File.createTempFile("state", ".ecs")
        try {
            val payload = ByteArray(100) { (it * 7).toByte() }
            val state = ByteBuffer.allocate(132).order(ByteOrder.LITTLE_ENDIAN)
                .putLong(0x3245544154534345).putLong(42).putLong(-4707893471835605763L).putLong(100).put(payload).array()
            file.writeBytes(state)
            assertTrue(SaveStateFileIntegrity.validate(file, GamePlatform.N64))
            assertTrue(SaveStateFileIntegrity.validate(file, GamePlatform.VB))
            for (at in listOf(32, 77, 131)) {
                file.writeBytes(state.copyOf().also { it[at] = (it[at].toInt() xor 16).toByte() })
                assertFalse(SaveStateFileIntegrity.validate(file, GamePlatform.N64))
            }
        } finally { file.delete() }
    }

    @Test fun wiiUStateHasAllItsPieces() {
        val file = File.createTempFile("state", ".ecs")
        try {
            fun piece(size: Int) = ByteBuffer.allocate(4 + size).order(ByteOrder.LITTLE_ENDIAN).putInt(size).array()
            val state = "ECDWIIU1".toByteArray() + piece(300) + piece(17) + piece(0)
            file.writeBytes(state)
            assertTrue(SaveStateFileIntegrity.validate(file, GamePlatform.WIIU))
            for (damaged in listOf(state.copyOf(state.size - 4), state.copyOf(state.size - 10), state + 0, "ECDWIIU0".toByteArray() + state.drop(8))) {
                file.writeBytes(damaged)
                assertFalse(SaveStateFileIntegrity.validate(file, GamePlatform.WIIU))
            }
        } finally { file.delete() }
    }

    @Test fun dsStateRequiresCompletedDeclaredLengthAndCurrentMajor() {
        val directory = Files.createTempDirectory("ds-state-integrity").toFile()
        try {
            val file = File(directory, "slot1.dss")
            val state = ByteBuffer.allocate(32).order(ByteOrder.LITTLE_ENDIAN)
                .put("MELN".toByteArray()).putShort(13).putShort(1).putInt(32).putInt(0).array()
            file.writeBytes(state)
            assertTrue(SaveStateFileIntegrity.validate(file, GamePlatform.NDS))
            file.writeBytes(state.copyOf(20))
            assertFalse(SaveStateFileIntegrity.validate(file, GamePlatform.NDS))
            state[4] = 12
            file.writeBytes(state)
            assertFalse(SaveStateFileIntegrity.validate(file, GamePlatform.NDS))
        } finally { directory.deleteRecursively() }
    }
}
