// SPDX-License-Identifier: GPL-3.0-or-later
// Both processors, and what they looked like at every event.
#pragma once
#include <cstdint>
#include <memory>

#include "cpu/cpu.h"

extern uint64_t seenAtEvents; // clock, pc, registers and system registers of every event so far
std::unique_ptr<vb::Cpu> makeWatchedInterpreter(const vb::CpuBus &bus);
std::unique_ptr<vb::Cpu> makeWatchedRecompiler(const vb::CpuBus &bus);

/** What one recompiler did since the start: instructions of the guest and of the host in its blocks, and those left to the
 *  interpreter. Only processors made by makeCounting() count. */
struct Work { uint64_t guest = 0, host = 0, interpreted = 0, blocks = 0; };
std::unique_ptr<vb::Cpu> makeCounting(const vb::CpuBus &bus);
Work workDone();

/** Code in RAM that was replaced again and again is left to the interpreter, but not for ever. Returns the mistakes. */
int checkReplacedCode();
