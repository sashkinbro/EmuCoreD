// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu

import com.sbro.emucored.core.platform.CoreId
import com.sbro.emucored.core.platform.session.CoreCheatCode
import com.sbro.emucored.core.platform.session.CoreCheatFormats
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class WiiUCheatTest {
    @get:Rule val temporary = TemporaryFolder()

    private val patch = "[Game_v2]\nmoduleMatches = 0x9F0A90B7 ; costs \$5\n0x02D452A4 = li r3, \$lives\n0x02D452A8 = li r4, \$coins"
    private val defaults = "[Default]\n\$lives = 1\n\$coins:int = 2\n"
    private fun cheat(chosen: String) = "[Set]\n$chosen\n$defaults[Patch]\n$patch"

    @Test fun `reads what a cheat chooses and leaves the patch alone`() {
        val cheat = WiiUCheat.parse(cheat("\$lives = 99"))!!
        assertEquals(mapOf("\$lives" to "99"), cheat.chosen)
        assertEquals(mapOf("\$lives" to "1", "\$coins" to "int|2"), cheat.defaults)
        assertEquals(patch, cheat.patch)
        assertEquals(cheat, WiiUCheat.parse(cheat("\$lives = 99").replace("\n", "\r\n")))
    }

    @Test fun `a cheat without switches is just its patch`() {
        assertNotNull(WiiUCheat.parse("[Patch]\n[Game]\nmoduleMatches = 0x6267BFD0\n0x02D452A4 = nop"))
    }

    @Test fun `text that is no cheat is refused`() {
        assertNull(WiiUCheat.parse(""))
        assertNull(WiiUCheat.parse("0x02D452A4 = nop"))
        assertNull(WiiUCheat.parse("[Patch]\n0x02D452A4 = nop"))
        assertNull(WiiUCheat.parse("[Set]\nlives\n[Patch]\n$patch"))
        assertNull("nobody gives \$coins", WiiUCheat.parse("[Default]\n\$lives = 1\n[Patch]\n$patch"))
    }

    @Test fun `only the Wii U core takes this format`() {
        val code = CoreCheatCode(WiiUCheat.FORMAT, cheat("\$lives = 99"))
        assertTrue(CoreCheatFormats.accepts(CoreId.ECD_WIIU, code))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_GCWII, code))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_WIIU, code.copy(code = "02000000 00000063")))
        assertTrue(CoreCheatFormats.supportsCore(CoreId.ECD_WIIU))
    }

    @Test fun `switches of one patch become one patch`() {
        val lives = WiiUCheat.parse(cheat("\$lives = 99"))!!
        val coins = WiiUCheat.parse(cheat("\$coins:int = 50"))!!
        val other = WiiUCheat.parse("[Patch]\nmoduleMatches = 1\n0x02D452A4 = nop")!!
        val merged = WiiUCheat.merge(listOf(lives, other, coins))
        assertEquals(2, merged.size)
        assertEquals(mapOf("\$lives" to "99", "\$coins" to "int|50"), merged[0].chosen)
    }

    @Test fun `writes a pack the core can read`() {
        val folder = WiiUCheat.write(temporary.root, WiiUCheat.merge(listOf(WiiUCheat.parse(cheat("\$lives = 99"))!!))).single()
        val rules = folder.resolve("rules.txt").readText()
        assertTrue(rules, rules.startsWith("[Definition]\ntitleIds = *\n"))
        assertTrue(rules, rules.endsWith("[Default]\n\$lives = 99\n\$coins:int = 2\n"))
        assertEquals(patch + "\n", folder.resolve("patch_cheat.asm").readText())
        assertEquals(folder, WiiUCheat.write(temporary.root, listOf(WiiUCheat.parse(cheat("\$lives = 99"))!!)).single())
    }
}
