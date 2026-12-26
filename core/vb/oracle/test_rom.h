// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

/** A game of our own: layers, sprites, turned layers, a picture drawn by the processor, sound, the pad, arithmetic. It shows
 *  another scene every 64 frames. `wait`: how it waits for the next frame, as games do in all three ways. */
enum class Wait { Poll, Flag, Halt };
std::vector<uint8_t> testRom(Wait wait);
/** Random instructions and data all over the memory. */
std::vector<uint8_t> noiseRom(uint32_t seed);
/** "poll", "flag", "halt", "noise<number>", or the path of a file; empty: cannot be read. */
std::vector<uint8_t> romByName(const std::string &name);
