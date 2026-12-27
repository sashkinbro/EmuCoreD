// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.platform.session

import com.sbro.emucored.core.gcwii.EcdGcWiiSessionEngine
import com.sbro.emucored.core.gb.EcdGbSessionEngine
import com.sbro.emucored.core.gba.EcdGbaSessionEngine
import com.sbro.emucored.core.nes.EcdNesSessionEngine
import com.sbro.emucored.core.n64.EcdN64SessionEngine
import com.sbro.emucored.core.snes.EcdSnesSessionEngine
import com.sbro.emucored.core.vb.EcdVbSessionEngine
import com.sbro.emucored.core.wiiu.WiiUSessionEngine
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.CoreId

/** Native runtime selection is separate from product/UI acceptance of a console. */
object AndroidCoreEngineFactory : CoreEngineFactory {
    override fun create(platform: ConsolePlatform): CoreSessionEngine? = when (platform.core) {
        CoreId.ECD_GCWII -> EcdGcWiiSessionEngine()
        CoreId.ECD_GBA -> EcdGbaSessionEngine()
        CoreId.ECD_GB -> EcdGbSessionEngine()
        CoreId.ECD_NES -> EcdNesSessionEngine()
        CoreId.ECD_SNES -> EcdSnesSessionEngine()
        CoreId.ECD_N64 -> EcdN64SessionEngine()
        CoreId.ECD_VB -> EcdVbSessionEngine()
        CoreId.ECD_WIIU -> WiiUSessionEngine(CoreId.ECD_WIIU)
        // The tested DS/3DS legacy bridge remains in use until its contract adapters are ready.
        CoreId.ECD_N3DS, CoreId.ECD_NDS -> null
    }
}
