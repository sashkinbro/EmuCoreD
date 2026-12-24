// SPDX-License-Identifier: GPL-3.0-or-later
// Small corrections to the shaders the core translates.
#pragma once

#include "Common/precompiled.h"

namespace emucored
{
	// Picks the corrections the starting game needs. Call it before the game's shaders are loaded.
	void ChooseShaderFixes(uint64 titleId, std::string_view titleName);
}

// The render targets (one bit each) that the current draw may write although its pixel shader has no value for them.
// Need for Speed Most Wanted draws leaves and fences this way over the light picture of the last frame, and the console
// shows them without any light of their own. Such a target gets zeros here. 0 for every other game.
uint32 EmuCoreD_UnwrittenTargets(const uint32* contextRegisters);
