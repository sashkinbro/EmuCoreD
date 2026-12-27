package com.sbro.emucored.core.vb

import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreOptionSchema
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class VbColoursTest {
    private val core = mutableMapOf<String, String>()
    private fun colours(hasPack: Boolean) = VbColours(hasPack) { key, value -> (key != "unknown").also { if (it) core[key] = value } }

    private fun picture(hasPack: Boolean, vararg changes: Pair<String, String>): Pair<String?, String?> {
        core.clear()
        val colours = colours(hasPack)
        // In any order the options may arrive in.
        for ((key, value) in CoreOptionSchema.resolve(ConsolePlatform.VB) + changes) assertTrue(key, colours.apply(key, value))
        return core["colour_mode"] to core["colour_tint"]
    }

    @Test fun aGameWithoutColoursOfItsOwnIsRed() {
        assertEquals("tint" to "red", picture(hasPack = false))
        assertEquals("tint" to "red", picture(hasPack = false, "colour_tint" to "green"))
        assertEquals("tint" to "red", picture(hasPack = true, "colour_packs" to "false"))
        assertEquals("game", picture(hasPack = true).first)
    }

    @Test fun theChoiceOfThePlayerComesFirst() {
        assertEquals("tint" to "green", picture(hasPack = false, "colour_mode" to "tint", "colour_tint" to "green"))
        for (mode in listOf("auto", "multicolor", "gradient"))
            for (hasPack in listOf(false, true)) assertEquals(mode, picture(hasPack, "colour_mode" to mode).first)
    }

    @Test fun aChangeDuringTheGameGoesBothWays() {
        val colours = colours(hasPack = true)
        colours.apply("colour_tint", "mint")
        colours.apply("colour_packs", "false")
        assertEquals("tint" to "red", core["colour_mode"] to core["colour_tint"])
        colours.apply("colour_packs", "true")
        assertEquals("game" to "mint", core["colour_mode"] to core["colour_tint"])
        assertFalse(colours.apply("unknown", "1"))
    }
}
