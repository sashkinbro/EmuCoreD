// SPDX-License-Identifier: GPL-3.0-or-later
// The V810 on ARM64: blocks of instructions become code that keeps guest registers in host registers and goes from block
// to block without coming back. Every difference from the interpreter, in a clock or a flag, is a bug.
//
// Time. A block runs only if its last instruction still begins before the next event; the check is at the jump to it.
// Otherwise the interpreter does the few instructions up to the event, so events come between the same two instructions.
//
// A loop of one block that waits, for a value in memory that an interrupt will write, goes round once. The rounds that would
// be the same are taken off the clock.
//
// What the interpreter does as well: everything rare (system registers, traps, bit strings, floating point), and what
// raises an exception. It works on the same registers, so nothing has to be handed over.
#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "arm64.h"
#include "v810_cpu.h"

class Recompiler : public V810
{
public:
   explicit Recompiler(const vb::CpuBus &bus);
   ~Recompiler() override;
   const char *name() const override { return "ARM64 code"; }
   bool ready() const { return Code != nullptr; }

   void run(EventHandler events) override;
   uint32 pc() const override { return InChip ? Hot.pc : GetPC(); }
   void invalidate(uint32 address, uint32 size) override;

   /* For the tests: how often each way through a block was taken. */
   struct Path { uint64 count; uint32 guest, host, pc; };
   static inline bool Counting = false; /* for the ones made from now on */
   const bool Counts_ = Counting;
   struct Work { uint64_t guest, host, interpreted, blocks; };
   Work work() const;
   const std::vector<Path> &paths() const { return Counts; }

private:
   struct Block
   {
      uint32 pc = 0;
      int32 last = 0;                  /* clocks from the start of the first instruction to that of the last one */
      const uint32 *body = nullptr;    /* `left` is less by `last` there; NULL: only for the interpreter */
      const uint32 *entry = nullptr;   /* from a jump that did not know the block */
      bool memoryFirst = false;        /* its clocks depend on what ran before */
      std::vector<uint16> source;      /* of blocks in RAM */
      std::vector<uint32> from;        /* edges that lead here */
   };
   /* A way out of a block to a place known beforehand. */
   struct Edge
   {
      uint32 *time, *jump, *undo; /* the instructions that change when the block it leads to is known */
      uint32 *cold;
      int32 clocks;
      uint32 target;
      Block *to;
      bool ordinary; /* the last instruction was neither a memory access nor a long one */
   };
   struct Jump { uint64 pc; const uint32 *code; };
   struct Answer { uint64 value, leave; };
   struct Instruction;
   class Compiler;
   friend class Compiler;

   static constexpr size_t kCodeSize = 8u << 20, kReserve = 128u << 10, kJumps = 4096, kMostBlocks = 32768;
   enum : uint32 { kTime, kLink, kStep, kJump }; /* why the code was left */

   uint32 *Code = nullptr, *CodeStart = nullptr;
   arm64::Emitter Emit;
   uint32 (*Enter)(Recompiler *, const uint32 *) = nullptr;
   const uint32 *Leave = nullptr;
   const uint32 *Slow[6] = {};

   std::vector<uint8 *> ReadPages, WritePages; /* for each 64 KB: what to add an address to; NULL: not plain memory */
   std::unordered_map<uint32, std::unique_ptr<Block>> Blocks;
   Block Nothing; /* where there is no memory to compile */
   std::vector<Edge> Edges;
   std::vector<Jump> Jumps;
   std::vector<Path> Counts;
   Work Before = {}; /* counted in code that is gone, and what was interpreted */
   std::vector<uint32> InPiece[512]; /* the blocks in every 128 bytes of the RAMs, which share these */
   std::vector<uint32> Changes; /* how often compiled code was written over lately, for every 128 bytes */
   uint32 Runs = 0;
   uint8 Map[512] = {};
   bool Killed = false, InChip = false;
   uint32 Flushes = 0;

   uint32 near(const void *member) const { return static_cast<uint32>(static_cast<const uint8 *>(member) - reinterpret_cast<const uint8 *>(this)); }
   void makeCommonCode();
   void flush();
   Block *blockAt(uint32 pc);
   Block *compile(uint32 pc);
   void step();
   void interpretSome(int32 steps);
   void patch(const Edge &edge);
   void kill(uint32 pc);
   void forget();
   void codeWritten(uint32 address) override;

   template <typename Access> static Answer slow(Recompiler *c, uint32 pc, int32 rest, int32 left, Access access);
   static Answer slowRead8(Recompiler *, uint32 address, int32 rest, uint32 pc, int32 left, uint32);
   static Answer slowRead16(Recompiler *, uint32 address, int32 rest, uint32 pc, int32 left, uint32);
   static Answer slowRead32(Recompiler *, uint32 address, int32 rest, uint32 pc, int32 left, uint32);
   static Answer slowWrite8(Recompiler *, uint32 address, int32 rest, uint32 pc, int32 left, uint32 value);
   static Answer slowWrite16(Recompiler *, uint32 address, int32 rest, uint32 pc, int32 left, uint32 value);
   static Answer slowWrite32(Recompiler *, uint32 address, int32 rest, uint32 pc, int32 left, uint32 value);
};
