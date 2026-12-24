// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

class StateStream;

// Both on the GPU thread, with all its commands done.
bool EmuCoreD_GpuCanBeSaved(std::string* why);
void EmuCoreD_GpuState(StateStream& stream);
