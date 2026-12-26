// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 EmuCore Team
#pragma once

#include <span>

// Remembers which code of a game was ever translated, and translates it before the game gets to it the next time: while
// the shaders are loaded for the modules a game starts with, and at once for those it loads by itself. Without this the
// slow interpreter runs every function until its translation is ready: the first quarter of a minute of a big game.
//
// Only what a game has used is translated. Assassin's Creed III has 180,000 functions, all of them make 1 GB of host
// code; it runs 30,000.
namespace PPCRecompilerAhead
{
	struct Progress
	{
		uint32 done;
		uint32 total;
	};

	// a title starts: reads its list and translates what is loaded, does not wait
	void Open(uint64 titleId);
	// a title ends: gives up what is left and writes the list
	void Close();
	// translates what is known of the modules that are new since the last call, and waits for it
	void ModulesLoaded();
	// false when there is nothing to do
	bool GetProgress(Progress& progress);

	// Entry points which were translated because the game got there. Any thread
	void Remember(std::span<const uint32> addresses);
	// writes the list when it has changed: at a pause, and now and then when the recompiler has nothing to do. Many games
	// end with their process
	void Save();
	void SaveIfDue();
}
