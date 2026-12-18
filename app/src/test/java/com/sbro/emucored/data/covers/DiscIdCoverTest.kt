package com.sbro.emucored.data.covers

import com.sbro.emucored.data.GameItem
import com.sbro.emucored.data.GamePlatform
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/** Renamed, abbreviated and multi-disc GameCube/Wii images must still find their cover. */
class DiscIdCoverTest {
    private val root = generateSequence(File(requireNotNull(System.getProperty("user.dir"))).canonicalFile) { it.parentFile }
        .first { File(it, "settings.gradle.kts").exists() }

    private fun catalog(key: String) = JSONObject(File(root, "app/src/main/assets/catalog/covers/$key.json").readText())

    @Test fun abbreviatedTwinSnakesFileFindsItsCoverFromTheDiscId() {
        val index = catalog("gamecube")
        val resolver = CoverIdentityResolver(index, emptyMap(), GamePlatform.GAMECUBE)
        // The reported file name alone cannot be matched.
        assertNull(resolver.resolve(null, "MGS - The Twin Snakes", GamePlatform.GAMECUBE))
        // Every region and both discs share the game ID prefix, so each resolves.
        for (id in listOf("GGSEA4", "GGSPA4", "GGSJA4")) {
            assertEquals(id, "4006", resolver.resolve(id, null, GamePlatform.GAMECUBE))
        }
        // An ID absent from the table still resolves through the game code.
        assertEquals("4006", resolver.resolve("GGSDA4", null, GamePlatform.GAMECUBE))
    }

    @Test fun discIdHintsAreMatchedBeforeNamesAndTravelWithTheTitles() {
        val titles = GameItem.resolveCoverLookupTitles(
            GamePlatform.GAMECUBE, "MGS - The Twin Snakes", "MGS - The Twin Snakes.rvz", "GGSEA4", "Metal Gear Solid"
        )
        assertEquals("MGS - The Twin Snakes.rvz", titles.first())
        assertTrue(CoverIndexRepository.discIdHint("GGSEA4") in titles)
        assertTrue("Metal Gear Solid" in titles)
        // Other consoles never receive disc hints.
        assertEquals(
            listOf("a.nds", "A"),
            GameItem.resolveCoverLookupTitles(GamePlatform.NDS, "A", "a.nds", "GGSEA4", "x")
        )
    }

    @Test fun everyDiscIdPointsAtAnExistingGameOfThatConsole() {
        for (key in listOf("gamecube", "wii")) {
            val index = catalog(key)
            val games = index.getJSONObject("games")
            val serials = index.getJSONObject("serials")
            assertTrue("$key has no disc IDs", serials.length() > 500)
            for (id in serials.keys()) {
                assertTrue("$key/$id", id.length in 3..6 && id.all { it in '0'..'9' || it in 'A'..'Z' })
                assertTrue("$key/$id -> ${serials.getString(id)}", games.has(serials.getString(id)))
            }
        }
    }
}
