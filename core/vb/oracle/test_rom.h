// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

/** A game of our own: layers, sprites, turned layers, a picture drawn by the processor, sound, the pad, arithmetic. It shows
 *  another scene every 64 frames. `wait`: how it waits for the next frame, as games do in all three ways. */
enum class Wait { Poll, Flag, Halt };
std::vector<uint8_t> testRom(Wait wait);
/** The same game as it is in menus: most frames repeat the picture. It is drawn anew every 32 frames, and in between only
 *  the light changes (fades, a shade switched off, other light on the left half), a drawing is stopped halfway, or the
 *  processor draws a little over it. */
std::vector<uint8_t> stillRom();
/** Random instructions and data all over the memory. */
std::vector<uint8_t> noiseRom(uint32_t seed);
/** "poll", "flag", "halt", "still", "noise<number>", or the path of a file; empty: cannot be read. */
std::vector<uint8_t> romByName(const std::string &name);
