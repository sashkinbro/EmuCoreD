package com.sbro.emucored.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RemoteTextureCatalogTest {
    private fun catalog(entry: String) = """{"schemaVersion": 1, "entries": [$entry]}"""

    private val linkOnly = """{
        "id": "mm3dhd", "name": "Majora's Mask 3D HD", "gameTitle": "Majora's Mask 3D",
        "titleIds": ["0004000000125500"], "version": "1.0", "authors": ["DeathWrench"],
        "downloadUrl": "https://github.com/DeathWrench/MM3DHD/releases",
        "sourceUrl": "https://github.com/DeathWrench/MM3DHD", "distribution": "link-only"
    }"""

    @Test fun packsThatLiveOnTheirAuthorsPageAreListed() {
        val pack = parseTextureCatalog(catalog(linkOnly)).single()
        assertTrue(pack.linkOnly)
        assertEquals(listOf("0004000000125500"), pack.serials)
        assertEquals("https://github.com/DeathWrench/MM3DHD/releases", pack.downloadUrl)
    }

    @Test fun anArchiveStillNeedsItsSizeAndHash() {
        val archive = linkOnly.replace("link-only", "archive")
        assertTrue(parseTextureCatalog(catalog(archive)).isEmpty())
        val whole = archive.dropLast(1) + """, "sizeBytes": 10, "fileCount": 2, "sha256": "${"a".repeat(64)}"}"""
        assertFalse(parseTextureCatalog(catalog(whole)).single().linkOnly)
    }
}
