package com.sbro.emucored.data

import java.io.File
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** One damaged record, or a damaged file, must never cost the other games their settings. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class)
class PerGameSettingsRecoveryTest {
    @get:Rule val folder = TemporaryFolder()
    private val file by lazy { File(folder.root, "per-game-settings.json") }
    private fun broken() = folder.root.listFiles().orEmpty().filter { ".broken-" in it.name }
    private fun rawKeys(): List<String> = JSONObject(file.readText()).getJSONArray("profiles").let { array ->
        (0 until array.length()).map { (array.get(it) as? JSONObject)?.optString("gameKey") ?: array.get(it).toString() }
    }

    /** Refuses the record a future version might write; everything else goes through the real parser. */
    private fun repository() = PerGameSettingsRepository(file) { json ->
        check(json.optString("renderer") != "future") { "unknown renderer" }
        json.toPerGameSettings()
    }

    private fun seed() = file.writeText(
        JSONObject().put("profiles", JSONArray()
            .put(PerGameSettings("/a.gba", "A").toJson())
            .put(JSONObject().put("gameKey", "/b.gba").put("renderer", "future").put("extra", 7))
            .put("not a record")
            .put(PerGameSettings("/c.gba", "C").toJson())
        ).toString()
    )

    @Test fun wrongFieldTypeKeepsTheProfile() {
        file.writeText("""{"profiles":[{"gameKey":"/a.gba","gameTitle":"A","renderer":"abc"},{"gameKey":"/c.gba","gameTitle":"C"}]}""")
        assertEquals(setOf("/a.gba", "/c.gba"), PerGameSettingsRepository(file).getAll().map { it.gameKey }.toSet())
    }

    @Test fun savingKeepsRecordsThisVersionCannotRead() {
        seed()
        val repository = repository()
        assertEquals(listOf("/a.gba", "/c.gba"), repository.getAll().map { it.gameKey })
        repository.save(PerGameSettings("/d.gba", "D"))
        repository.delete("/a.gba")
        assertEquals(setOf("/b.gba", "not a record", "/c.gba", "/d.gba"), rawKeys().toSet())
        val raw = JSONObject(file.readText()).getJSONArray("profiles")
        val kept = (0 until raw.length()).mapNotNull(raw::optJSONObject).first { it.optString("gameKey") == "/b.gba" }
        assertEquals(7, kept.getInt("extra"))
        assertTrue(broken().isEmpty())
    }

    @Test fun replacingAnUnreadableProfileKeepsACopyOfIt() {
        seed()
        val before = file.readText()
        repository().save(PerGameSettings("/b.gba", "B"))
        assertNotNull(repository().get("/b.gba"))
        assertEquals(1, rawKeys().count { it == "/b.gba" })
        assertEquals(before, broken().single().readText())
    }

    @Test fun truncatedFileIsCopiedBeforeANewOneIsWritten() {
        file.writeText("""{"profiles":[{"gameKey":"/a.gba","gameTi""")
        val before = file.readText()
        assertNull(repository().get("/a.gba"))
        assertEquals("reading must not touch the file", before, file.readText())
        repository().save(PerGameSettings("/c.gba", "C"))
        assertEquals(listOf("/c.gba"), rawKeys())
        assertEquals(before, broken().single().readText())
    }

    @Test fun anotherWriterIsSeenAndAnUpdateCanDecline() {
        val first = PerGameSettingsRepository(file)
        val second = PerGameSettingsRepository(file)
        first.save(PerGameSettings("/a.gba", "A"))
        assertNotNull(second.get("/a.gba"))
        first.update("/a.gba") { it!!.copy(gameTitle = "Renamed") }
        assertEquals("Renamed", second.get("/a.gba")!!.gameTitle)
        first.delete("/a.gba")
        second.update("/a.gba") { existing -> existing?.copy(gameTitle = "Back again") }
        assertNull(first.get("/a.gba"))
        assertTrue(first.getAll().isEmpty())
    }

    @Test fun unfinishedWriteOfAnOlderBuildIsRecovered() {
        val good = JSONObject().put("profiles", JSONArray().put(PerGameSettings("/a.gba", "A").toJson())).toString()
        File(file.path + ".bak").writeText(good)
        file.writeText("{interrupted")
        assertNotNull(repository().get("/a.gba"))
        repository().save(PerGameSettings("/c.gba", "C"))
        assertEquals(setOf("/a.gba", "/c.gba"), rawKeys().toSet())
        assertTrue(!File(file.path + ".bak").exists())
    }
}
