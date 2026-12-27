// SPDX-License-Identifier: GPL-3.0-or-later
// All the machine knows of its processor: run until told to stop, registers, bus, interrupts, changed code.
#pragma once

#include <memory>

#include "../base/state.h"
#include "../base/types.h"

namespace vb
{
   /* Where the processor finds things. A region is 16 MB, chosen by address bits 24-26. */
   struct CpuBus
   {
      /* Plain memory of a power of two, 64 KB at least, repeated over its region. The processor reads and writes it by
       * itself and fetches instructions from it. */
      struct Region
      {
         uint8 *base   = nullptr;
         uint32 mask   = 0; /* size - 1 */
         bool writable = false;
      } region[8];

      /* Plain memory of a chip that wants to know whether anything in it is another value now: *changes grows then. The
       * functions below serve it too; a processor may do without them. */
      struct Window
      {
         uint32 from = 0, size = 0; /* size 0: not used */
         uint8 *base     = nullptr;
         uint64 *changes = nullptr;
      } window[2];

      /* Everything else, and writes to a region that is not writable. The clock can be moved on. Addresses of halfwords
       * are even; a word is two halfwords, the low one first. */
      uint8 (*read8)(v810_timestamp_t &clock, uint32 address)               = nullptr;
      uint16 (*read16)(v810_timestamp_t &clock, uint32 address)             = nullptr;
      void (*write8)(v810_timestamp_t &clock, uint32 address, uint8 value)   = nullptr;
      void (*write16)(v810_timestamp_t &clock, uint32 address, uint16 value) = nullptr;
   };

   class Cpu
   {
   public:
      /* Called when the clock has reached nextEvent: does what is due and returns the time of the next event. */
      using EventHandler = v810_timestamp_t (*)(v810_timestamp_t clock);

      virtual ~Cpu() = default;

      /* For the log. */
      virtual const char *name() const = 0;

      virtual void reset() = 0;
      /* Runs until stop() was called, by an event as a rule. The clock when it ended is in `clock`. */
      virtual void run(EventHandler events) = 0;
      virtual void stop() = 0;
      /* The highest interrupt asked for, 0-15; -1: none. */
      virtual void setInterrupt(int level) = 0;

      /* Exact inside the bus functions and events too, but for r26 to r30 while a bit string instruction works.
       * pc: the next instruction there. */
      virtual uint32 pc() const = 0;
      virtual void setPc(uint32 address) = 0;
      virtual const uint32 *registers() const = 0; /* r0 to r31 */
      virtual const uint32 *systemRegisters() const = 0; /* 32, by their numbers */
      virtual void setRegister(unsigned which, uint32 value) = 0;

      /* Somebody else than the processor wrote to a plain region that may hold instructions: a cheat, a save state. */
      virtual void invalidate(uint32 address, uint32 size) = 0;
      virtual int stateAction(StateMem *sm, int load, int data_only) = 0;

      /* Never below 0. */
      v810_timestamp_t clock     = 0;
      v810_timestamp_t nextEvent = 0x7FFFFFFF;
      /* Not 0 after the processor itself wrote to a plain region or a window. Whoever wants to know sets it back. */
      uint64 wrote = 0;

      /* Takes `by` off both times, at the end of a frame. */
      void rebase(v810_timestamp_t by)
      {
         clock     -= by;
         nextEvent -= by;
      }
   };

   /* The reference: one instruction after the other. */
   std::unique_ptr<Cpu> createInterpreter(const CpuBus &bus);
   /* The same results from ARM64 code made as the program runs. NULL: the system gives no memory for code. */
   std::unique_ptr<Cpu> createRecompiler(const CpuBus &bus);
}
