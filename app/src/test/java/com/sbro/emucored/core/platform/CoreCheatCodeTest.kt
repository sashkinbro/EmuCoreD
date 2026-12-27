package com.sbro.emucored.core.platform

import com.sbro.emucored.core.platform.session.CoreCheatCode
import com.sbro.emucored.core.platform.session.CoreCheatFormats
import org.junit.Assert.*
import org.junit.Test

class CoreCheatCodeTest {
    @Test fun unsupportedFormatsCannotReachAnotherConsole() {
        assertTrue(CoreCheatFormats.accepts(CoreId.ECD_GB, CoreCheatCode("gb-gameshark", "010315DA")))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_GB, CoreCheatCode("nds-action-replay", "02000000 00000063")))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_GBA, CoreCheatCode("gba-device-unspecified", "DEADBEEF CAFEBABE")))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_NES, CoreCheatCode("retroarch-memory", "00AE:41")))
    }

    @Test fun malformedOrPartialCodesAreRejectedBeforeNativeReplacement() {
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_GBA, CoreCheatCode("gba-codebreaker", "8201227C FFF")))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_GB, CoreCheatCode("gb-gameshark", "01ZZ15DA")))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_SNES, CoreCheatCode("snes-game-genie", "C2B7-6D0Z")))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_NDS, CoreCheatCode("nds-action-replay", "02000000")))
        for (code in listOf("05001234:7F", "07FFFFFE:0063", "06000010:DEADBEEF"))
            assertTrue(code, CoreCheatFormats.accepts(CoreId.ECD_VB, CoreCheatCode("vb-raw", code)))
        for (code in listOf("05001234:7", "05001234:123456", "04001234:7F", "5001234:7F", "05001234 7F"))
            assertFalse(code, CoreCheatFormats.accepts(CoreId.ECD_VB, CoreCheatCode("vb-raw", code)))
        assertFalse(CoreCheatFormats.accepts(CoreId.ECD_NES, CoreCheatCode("vb-raw", "05001234:7F")))
        assertTrue(CoreCheatFormats.accepts(CoreId.ECD_NES, CoreCheatCode("nes-raw-address-value", "0033:09")))
    }
}
