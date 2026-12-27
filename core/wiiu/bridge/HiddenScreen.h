// SPDX-License-Identifier: GPL-3.0-or-later
// A Wii U game draws its scene twice, for the TV and for the GamePad, and often only one of them is on the device's
// display. Pictures nobody uses are not drawn: neither the player, nor another picture that is used, nor the game.
//
// A picture is written in runs: a run starts with a clear or with the first draw after its content was used. Games write
// the same picture in the same order every frame, so the runs of a frame are told apart by their number. A run whose
// content was not used for kSureAfter frames is left out until something uses it again.
#pragma once
#include "Common/precompiled.h"

// The picture at <address> goes to a screen that is shown to the player.
void EmuCoreD_NoteShown(MPTR address);
// The content of the picture is needed: a shader samples it, it is copied, or the game reads it back.
void EmuCoreD_NoteTextureUse(MPTR address);
// A draw that was left out samples the picture. Nobody needs the content because of that, but the runs keep their numbers.
void EmuCoreD_NoteUseLeftOut(MPTR address);
// The buffer at <address>, <pitch> x <height>, is about to be cleared. True: leave the clear out.
bool EmuCoreD_SkipClear(MPTR address, uint32 pitch, uint32 height);
// The coming draws go to the current render targets. True: leave them out. <mustRun>: something besides the targets
// depends on them. <vertices>: the size of the first draw.
bool EmuCoreD_SkipDraws(bool mustRun, uint32 vertices);
