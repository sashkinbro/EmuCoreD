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
/** The same game drawing the same picture again and again. Every seven frames one of the things that a drawing is made from
 *  changes, the processor writes over a picture, or a drawing is stopped halfway. */
std::vector<uint8_t> quietRom();
/** Pictures that stay while the colours for them have to change: by layer, and of a colour pack where each eye has a layer
 *  of its own. */
std::vector<uint8_t> layersRom();
std::vector<uint8_t> pairsRom();
/** Random instructions and data all over the memory. */
std::vector<uint8_t> noiseRom(uint32_t seed);
/** "poll", "flag", "halt", "still", "quiet", "layers", "pairs", "noise<number>", or the path of a file; empty: cannot be read. */
std::vector<uint8_t> romByName(const std::string &name);
