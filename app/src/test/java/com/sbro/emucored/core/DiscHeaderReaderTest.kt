package com.sbro.emucored.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.io.ByteArrayOutputStream
import java.util.zip.Deflater

class DiscHeaderReaderTest {
    private fun header(id: String, name: String, gameCube: Boolean = true, disc: Int = 0, charset: String = "ISO-8859-1"): ByteArray {
        val bytes = ByteArray(0x60)
        id.toByteArray(Charsets.ISO_8859_1).copyInto(bytes)
        bytes[6] = disc.toByte()
        name.toByteArray(charset(charset)).copyInto(bytes, 0x20)
        val magic = if (gameCube) intArrayOf(0xC2, 0x33, 0x9F, 0x3D) else intArrayOf(0x5D, 0x1C, 0x9E, 0xA3)
        magic.forEachIndexed { i, v -> bytes[(if (gameCube) 0x1C else 0x18) + i] = v.toByte() }
        return bytes
    }

    private fun source(image: ByteArray) = DiscHeaderReader.Source { offset, length ->
        if (offset + length > image.size) null else image.copyOfRange(offset.toInt(), offset.toInt() + length)
    }

    private fun place(image: ByteArray, offset: Int, bytes: ByteArray) = bytes.copyInto(image, offset)

    @Test fun plainImageIsReadFromTheStart() {
        val image = ByteArray(0x100)
        place(image, 0, header("GGSEA4", "Metal Gear Solid: The Twin Snakes", disc = 1))
        val result = DiscHeaderReader.parse(source(image))!!
        assertEquals("GGSEA4", result.gameId)
        assertEquals(1, result.discNumber)
        assertEquals("Metal Gear Solid: The Twin Snakes", result.internalName)
    }

    @Test fun rvzAndWiaKeepTheHeaderAtFixedOffset() {
        for (magic in listOf("RVZ\u0001", "WIA\u0001")) {
            val image = ByteArray(0x200)
            place(image, 0, magic.toByteArray(Charsets.ISO_8859_1))
            place(image, 0x58, header("SOUE01", "The Legend of Zelda Skyward Sword", gameCube = false))
            val result = DiscHeaderReader.parse(source(image))!!
            assertEquals("SOUE01", result.gameId)
            assertEquals("The Legend of Zelda Skyward Sword", result.internalName)
        }
    }

    @Test fun cisoAndWbfsHeadersAreFound() {
        val ciso = ByteArray(0x8100)
        place(ciso, 0, "CISO".toByteArray())
        place(ciso, 0x8000, header("GP7E01", "Mario Party 7"))
        assertEquals("GP7E01", DiscHeaderReader.parse(source(ciso))!!.gameId)
        val wbfs = ByteArray(0x400)
        place(wbfs, 0, "WBFS".toByteArray())
        wbfs[8] = 9
        place(wbfs, 0x200, header("RB4E08", "resident evil 4 Wii edition (E)", gameCube = false))
        assertEquals("RB4E08", DiscHeaderReader.parse(source(wbfs))!!.gameId)
    }

    @Test fun gczFirstBlockIsInflated() {
        val deflater = Deflater()
        val raw = header("G8ME01", "Paper Mario") + ByteArray(0x100)
        deflater.setInput(raw)
        deflater.finish()
        val compressed = ByteArrayOutputStream().also {
            val buffer = ByteArray(1024)
            while (!deflater.finished()) it.write(buffer, 0, deflater.deflate(buffer))
        }.toByteArray()
        val blocks = 1
        val image = ByteArray(0x20 + 12 * blocks + compressed.size)
        intArrayOf(0xC0, 0x01, 0x0B, 0xB1).forEachIndexed { i, v -> image[i] = v.toByte() }
        image[8] = compressed.size.toByte()
        image[0x18] = blocks.toByte()
        compressed.copyInto(image, 0x20 + 12 * blocks)
        val result = DiscHeaderReader.parse(source(image))!!
        assertEquals("G8ME01", result.gameId)
        assertEquals("Paper Mario", result.internalName)
    }

    @Test fun japaneseNamesAreDecodedAsShiftJis() {
        val image = ByteArray(0x100)
        place(image, 0, header("GC6J01", "ポケモン", charset = "Shift_JIS"))
        assertEquals("ポケモン", DiscHeaderReader.parse(source(image))!!.internalName)
    }

    @Test fun unknownImagesYieldNoHeader() {
        assertNull(DiscHeaderReader.parse(source(ByteArray(0x100))))
        assertNull(DiscHeaderReader.parse(source(ByteArray(8))))
    }
}
