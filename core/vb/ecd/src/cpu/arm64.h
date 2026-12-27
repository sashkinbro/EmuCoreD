// SPDX-License-Identifier: GPL-3.0-or-later
// Writes the few ARM64 instructions the recompiler uses. W registers unless the name ends in X.
#pragma once

#include <cstdint>

namespace arm64
{
   using Reg = unsigned; // 0-30; 31 is "zero" or the stack pointer, by instruction
   constexpr Reg ZR = 31, SP = 31, LR = 30;

   enum Cond : uint32_t { EQ, NE, CS, CC, MI, PL, VS, VC, HI, LS, GE, LT, GT, LE, AL };
   constexpr Cond inverse(Cond c) { return static_cast<Cond>(c ^ 1); }

   enum Alu : uint32_t { Add = 0x0B000000, Adds = 0x2B000000, Sub = 0x4B000000, Subs = 0x6B000000, And = 0x0A000000, Orr = 0x2A000000,
                         Eor = 0x4A000000, Ands = 0x6A000000, Orn = 0x2A200000 };
   enum Shift : uint32_t { Lsl = 0x1AC02000, Lsr = 0x1AC02400, Asr = 0x1AC02800 };
   // With a base and an unsigned 32-bit offset.
   enum Mem : uint32_t { Ldrb = 0x38600000, Ldrsb = 0x38E00000, Ldrh = 0x78600000, Ldrsh = 0x78E00000, Ldr = 0xB8600000,
                         Strb = 0x38200000, Strh = 0x78200000, Str = 0xB8200000 };

   // A number as the immediate of and, orr, eor.
   inline bool logicalImmediate(uint32_t v, uint32_t &field)
   {
      if (v == 0 || v == ~0u) return false;
      unsigned size = 32;
      while (size > 2)
      {
         const unsigned half = size / 2;
         const uint32_t mask = (1u << half) - 1;
         if ((v & mask) != ((v >> half) & mask)) break;
         size = half;
      }
      const uint32_t mask = size == 32 ? ~0u : (1u << size) - 1;
      v &= mask;
      for (unsigned r = 0; r < size; ++r)
      {
         const uint32_t turned = r ? ((v >> r) | (v << (size - r))) & mask : v;
         if (turned & (turned + 1)) continue;
         const unsigned ones = static_cast<unsigned>(__builtin_popcount(turned));
         field = ((size - r) % size) << 16 | ((~(size * 2 - 1) & 0x3F) | (ones - 1)) << 10;
         return true;
      }
      return false;
   }

   class Emitter
   {
   public:
      uint32_t *at = nullptr;

      void word(uint32_t w) { *at++ = w; }

      void alu(Alu op, Reg d, Reg n, Reg m) { word(op | m << 16 | n << 5 | d); }
      void aluLsl(Alu op, Reg d, Reg n, Reg m, unsigned by) { word(op | m << 16 | by << 10 | n << 5 | d); }
      void aluX(Alu op, Reg d, Reg n, Reg m, unsigned lsl = 0) { word(op | 1u << 31 | m << 16 | lsl << 10 | n << 5 | d); }
      void mov(Reg d, Reg m) { if (d != m) alu(Orr, d, ZR, m); }
      void movX(Reg d, Reg m) { aluX(Orr, d, ZR, m); }

      static bool fitsAdd(int32_t v) { return v > -4096 && v < 4096; }
      // d = n + v; flags as an addition or a subtraction, by the sign of v. n and d: 31 is the stack pointer (d: zero with flags).
      static uint32_t addWord(Reg d, Reg n, int32_t v, bool flags)
      {
         const uint32_t op = (v < 0 ? 0x51000000 : 0x11000000) | (flags ? 1u << 29 : 0);
         return op | static_cast<uint32_t>(v < 0 ? -v : v) << 10 | n << 5 | d;
      }
      void add(Reg d, Reg n, int32_t v, bool flags = false) { word(addWord(d, n, v, flags)); }

      void imm(Reg d, uint32_t v)
      {
         uint32_t field;
         if (!(v >> 16)) word(0x52800000 | v << 5 | d);
         else if (!(v & 0xFFFF)) word(0x52A00000 | (v >> 16) << 5 | d);
         else if (!(~v >> 16)) word(0x12800000 | (~v & 0xFFFF) << 5 | d);
         else if (!(~v & 0xFFFF)) word(0x12A00000 | (~v >> 16) << 5 | d);
         else if (logicalImmediate(v, field)) word(0x32000000 | field | ZR << 5 | d);
         else
         {
            word(0x52800000 | (v & 0xFFFF) << 5 | d);
            word(0x72A00000 | (v >> 16) << 5 | d);
         }
      }
      void immX(Reg d, uint64_t v)
      {
         word(0xD2800000 | static_cast<uint32_t>(v & 0xFFFF) << 5 | d);
         for (unsigned part = 1; part < 4; ++part)
            if (const uint32_t bits = v >> (16 * part) & 0xFFFF) word(0xF2800000 | part << 21 | bits << 5 | d);
      }

      void logic(Alu op, Reg d, Reg n, uint32_t field) { word((op == And ? 0x12000000 : op == Orr ? 0x32000000 : op == Eor ? 0x52000000 : 0x72000000) | field | n << 5 | d); }

      void ubfm(Reg d, Reg n, unsigned r, unsigned s) { word(0x53000000 | r << 16 | s << 10 | n << 5 | d); }
      void sbfm(Reg d, Reg n, unsigned r, unsigned s) { word(0x13000000 | r << 16 | s << 10 | n << 5 | d); }
      void bits(Reg d, Reg n, unsigned from, unsigned count) { ubfm(d, n, from, from + count - 1); }
      void lsl(Reg d, Reg n, unsigned by) { by ? ubfm(d, n, 32 - by, 31 - by) : mov(d, n); }
      void lsr(Reg d, Reg n, unsigned by) { by ? ubfm(d, n, by, 31) : mov(d, n); }
      void asr(Reg d, Reg n, unsigned by) { by ? sbfm(d, n, by, 31) : mov(d, n); }
      void insert(Reg d, Reg n, unsigned to, unsigned count) { word(0x33000000 | ((32 - to) & 31) << 16 | (count - 1) << 10 | n << 5 | d); }
      void bitsX(Reg d, Reg n, unsigned from, unsigned count) { word(0xD3400000 | from << 16 | (from + count - 1) << 10 | n << 5 | d); }
      void sextwX(Reg d, Reg n) { word(0x93407C00 | n << 5 | d); }
      void shift(Shift op, Reg d, Reg n, Reg m) { word(op | m << 16 | n << 5 | d); }
      void shiftX(Shift op, Reg d, Reg n, Reg m) { word(op | 1u << 31 | m << 16 | n << 5 | d); }

      void smullX(Reg d, Reg n, Reg m) { word(0x9B207C00 | m << 16 | n << 5 | d); }
      void umullX(Reg d, Reg n, Reg m) { word(0x9BA07C00 | m << 16 | n << 5 | d); }
      void msub(Reg d, Reg n, Reg m, Reg a) { word(0x1B008000 | m << 16 | a << 10 | n << 5 | d); }
      void sdiv(Reg d, Reg n, Reg m) { word(0x1AC00C00 | m << 16 | n << 5 | d); }
      void udiv(Reg d, Reg n, Reg m) { word(0x1AC00800 | m << 16 | n << 5 | d); }

      void cset(Reg d, Cond c) { word(0x1A9F07E0 | inverse(c) << 12 | d); }
      void readFlags(Reg d) { word(0xD53B4200 | d); }
      void writeFlags(Reg n) { word(0xD51B4200 | n); }

      void load(Reg t, Reg n, uint32_t offset) { word(0xB9400000 | offset / 4 << 10 | n << 5 | t); }
      void store(Reg t, Reg n, uint32_t offset) { word(0xB9000000 | offset / 4 << 10 | n << 5 | t); }
      void loadX(Reg t, Reg n, uint32_t offset) { word(0xF9400000 | offset / 8 << 10 | n << 5 | t); }
      void storeX(Reg t, Reg n, uint32_t offset) { word(0xF9000000 | offset / 8 << 10 | n << 5 | t); }
      void loadByte(Reg t, Reg n, uint32_t offset) { word(0x39400000 | offset << 10 | n << 5 | t); }
      void loadPairX(Reg a, Reg b, Reg n, int offset) { word(0xA9400000 | (static_cast<uint32_t>(offset / 8) & 127) << 15 | b << 10 | n << 5 | a); }
      void storePairX(Reg a, Reg b, Reg n, int offset) { word(0xA9000000 | (static_cast<uint32_t>(offset / 8) & 127) << 15 | b << 10 | n << 5 | a); }
      void memory(Mem op, Reg t, Reg base, Reg offset) { word(op | offset << 16 | 0x4800 | base << 5 | t); }
      // t = table[index], pointers.
      void entryX(Reg t, Reg table, Reg index) { word(0xF8605800 | index << 16 | table << 5 | t); }

      void call(Reg n) { word(0xD63F0000 | n << 5); }
      void jump(Reg n) { word(0xD61F0000 | n << 5); }
      void ret() { word(0xD65F03C0); }

      // Jumps to `to`, or to be filled in with aim() later.
      uint32_t *b(const uint32_t *to = nullptr) { return branch(0x14000000, to); }
      uint32_t *bl(const uint32_t *to) { return branch(0x94000000, to); }
      uint32_t *bcond(Cond c, const uint32_t *to = nullptr) { return branch(0x54000000 | c, to); }
      uint32_t *cbz(Reg t, const uint32_t *to = nullptr) { return branch(0x34000000 | t, to); }
      uint32_t *cbnz(Reg t, const uint32_t *to = nullptr) { return branch(0x35000000 | t, to); }
      uint32_t *cbzX(Reg t, const uint32_t *to = nullptr) { return branch(0xB4000000 | t, to); }

      static void aim(uint32_t *from, const uint32_t *to)
      {
         const auto distance = static_cast<uint32_t>(to - from);
         if ((*from & 0x7C000000) == 0x14000000) *from = (*from & 0xFC000000) | (distance & 0x03FFFFFF);
         else *from = (*from & 0xFF00001F) | (distance & 0x7FFFF) << 5;
      }

   private:
      uint32_t *branch(uint32_t w, const uint32_t *to)
      {
         uint32_t *from = at;
         word(w);
         if (to) aim(from, to);
         return from;
      }
   };
}
