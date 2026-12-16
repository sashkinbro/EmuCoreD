package com.sbro.emucored.data

import org.junit.Assert.assertEquals
import org.junit.Test

class GithubFileMirrorsTest {
    @Test
    fun rawRepositoryFileGetsGithubAndJsDelivrMirrors() {
        assertEquals(
            listOf(
                "https://raw.githubusercontent.com/sashkinbro/EmuCoreD-Cheat/main/files/SLUS-20946.pnach",
                "https://github.com/sashkinbro/EmuCoreD-Cheat/raw/main/files/SLUS-20946.pnach",
                "https://cdn.jsdelivr.net/gh/sashkinbro/EmuCoreD-Cheat@main/files/SLUS-20946.pnach"
            ),
            githubFileMirrors("https://raw.githubusercontent.com/sashkinbro/EmuCoreD-Cheat/main/files/SLUS-20946.pnach")
        )
    }

    @Test
    fun releaseAssetsAndOtherHostsStayAsTheyAre() {
        val asset = "https://github.com/sashkinbro/EmuCoreD-Textures/releases/download/t/pack.zip"
        assertEquals(listOf(asset), githubFileMirrors(asset))
        val short = "https://raw.githubusercontent.com/sashkinbro/repo"
        assertEquals(listOf(short), githubFileMirrors(short))
    }
}
