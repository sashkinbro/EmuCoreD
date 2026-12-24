// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <string>

// Writes the whole state of the game into the file, or puts the game back into the state of the file. The game's threads
// have to be allowed to run (not paused). Blocks for a second or two. Empty when it worked, otherwise what went wrong:
// "busy" (the game could not be stopped at a safe place), "other_version", "other_game", "damaged", "storage", "not_ready" (the game
// has not loaded the same modules yet) or "failed" (only
// this one leaves the game in a state in which it can't go on).
std::string EmuCoreD_QuickSave(const std::string& path, bool load);

// For the GPU thread, whenever it has nothing to do.
extern std::atomic_bool g_emucoredQuickSaveWaits;
void EmuCoreD_QuickSaveStep();
