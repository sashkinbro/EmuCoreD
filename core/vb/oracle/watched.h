// SPDX-License-Identifier: GPL-3.0-or-later
// Both processors, and what they looked like at every event.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "cpu/cpu.h"

extern uint64_t seenAtEvents; // clock, pc, registers and system registers of every event so far
std::unique_ptr<vb::Cpu> makeWatchedInterpreter(const vb::CpuBus &bus);
std::unique_ptr<vb::Cpu> makeWatchedRecompiler(const vb::CpuBus &bus);

/** What one recompiler did since the start: instructions of the guest and of the host in its blocks, and those left to the
 *  interpreter. Only processors made by makeCounting() count. */
struct Work { uint64_t guest = 0, host = 0, interpreted = 0, blocks = 0; };
std::unique_ptr<vb::Cpu> makeCounting(const vb::CpuBus &bus);
Work workDone();
/** Prints the ways through blocks that take most instructions of the host, with those of the guest from this ROM.
 *  The first call only remembers where the counts stand. */
void showHottest(size_t most, const std::vector<uint8_t> &rom);

/** Code in RAM that was replaced again and again is left to the interpreter, but not for ever. Returns the mistakes. */
int checkReplacedCode();
