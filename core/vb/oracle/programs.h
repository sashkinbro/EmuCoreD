// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "cpu/cpu.h"

using MakeCpu = std::unique_ptr<vb::Cpu> (*)(const vb::CpuBus &);

struct ProgramOptions {
  std::string only; // one kind of program
  uint32_t count = 20000, seed = 1;
  uint32_t examples = 3; // how many differences are printed
};
/** Random programs in both processors: `reference` in one go, `tested` in many short pieces and from a save state taken in
 *  the other one. Registers, memory, clock, and every access to the chips must be equal. Returns the differences. */
int comparePrograms(MakeCpu reference, MakeCpu tested, const ProgramOptions &options);
/** Every floating-point operation with awkward operands, as one number; the right one was taken from softfloat 2b. */
uint64_t fpuHash();
