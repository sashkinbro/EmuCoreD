// SPDX-License-Identifier: GPL-3.0-or-later
#include "recompiler.h"

#include <sys/mman.h>

#include <algorithm>
#include <cstring>

#include "../base/masmem.h"
#include "../base/math_ops.h"
#include "v810_opt.h"

using namespace arm64;

namespace
{
/* w0 to w3, x16 and x17 are for the moment. In between, at every place where a block can be left: */
constexpr Reg kCarry = 23;  /* PSW's CY, 0 or 1 */
constexpr Reg kFlags = 24;  /* S, Z and OV as N, Z and V of the host's flag register; its C means nothing */
constexpr Reg kLeft = 25;   /* clocks to the next event, less those from the start of the block to its last instruction */
constexpr Reg kWrite = 26, kRead = 27; /* tables of pages */
constexpr Reg kThis = 28;
constexpr Reg kPc = 16, kLastop = 17;  /* on the way out */

/* Where the guest's registers are; -1: in memory. */
constexpr int kHost[32] = {-1, 4,  -1, 5,  -1, -1, 6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                           19, 20, 21, 22, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 29};
constexpr bool isKeptByCalls(int host) { return host >= 19; }

constexpr unsigned kMostInstructions = 48, kMostExits = 6;
constexpr int32 kMostClocks = 1900;
constexpr uint32 kManyChanges = 40, kRunsToForget = 32;

template <typename F> void eachPiece(uint32 address, uint32 size, F &&f)
{
   const uint32 first = address & 0xFFFF;
   for (uint32 piece = first >> 7; piece <= (first + size - 1) >> 7; piece++) f(piece & 511);
}

bool isBranch(uint16 half) { return half >> 13 == 4; }
uint32 operationOf(uint16 half) { return isBranch(half) ? 0x40 + (half >> 9 & 15) : half >> 10; }

bool isLoad(uint32 op) { return op == LD_B || op == LD_H || op == LD_W || op == IN_B || op == IN_H || op == IN_W; }
bool isStore(uint32 op) { return op == ST_B || op == ST_H || op == ST_W || op == OUT_B || op == OUT_H || op == OUT_W; }
/* Its clocks depend on the instruction before it. */
bool looksBack(uint32 op) { return (isLoad(op) && op < IN_B) || isStore(op); }

bool isForInterpreter(uint32 op)
{
   switch (op)
   {
      case TRAP: case RETI: case HALT: case 0x1B: case LDSR: case STSR: case EI: case DI: case BSTR: case CAXI: case FPP: case 0x32: case 0x36:
         return true;
   }
   return false;
}
}

struct Recompiler::Instruction
{
   uint32 pc;
   uint16 half, second;
   uint32 op;       /* as in v810_opt.h, branches from 0x40 */
   int32 start;     /* clocks from the start of the block */
   int32 clocks;    /* not taken, for a branch */
   int32 access;    /* clocks from its start until it reads or writes */
   int32 lastop;    /* what the interpreter's lastop is after it */
   bool needSZ, needCY; /* somebody may look at the flags after it */

   uint32 first() const { return half & 31; }
   uint32 other() const { return half >> 5 & 31; }
   uint32 next() const { return pc + (op >= MOVEA && op < BV ? 4 : 2); }
};

/* One block. */
class Recompiler::Compiler
{
public:
   Compiler(Recompiler &owner, Block &block) : c(owner), e(owner.Emit), b(block) {}

   void decode(const uint8 *memory, uint32 room);
   void write();
   bool empty() const { return code.empty(); }
   uint32 bytes() const { return end - b.pc; }

private:
   Recompiler &c;
   Emitter &e;
   Block &b;
   std::vector<Instruction> code;
   uint32 end = 0;       /* behind the last instruction */
   bool rare = false;    /* what follows is for the interpreter */
   bool open = true;     /* the last instruction goes on to the next one */
   int32 total = 0;

   enum { Nowhere, Addition, Subtraction, Logic } flags = Nowhere; /* what the host's own flags are from */
   bool marked = false;  /* `wrote` is set for sure */
   struct { bool known; uint32 value; } fixed[32] = {};

   struct Memory_
   {
      const Instruction *i;
      uint32 *from[2];
      const uint32 *back;
      Reg address, value;
      const uint32 *slow;
      bool known;    /* at this address */
      uint32 at;
   };
   struct Exit { uint32 *from; const Instruction *i; uint32 target; int32 clocks; uint32 host; };
   std::vector<Memory_> accesses;
   std::vector<Exit> taken, steps;
   std::vector<uint32> pending; /* edges without their cold part */
   uint32 counting = 0;         /* instructions that only count */

   static int32 cost(uint32 op, int32 lastop, int32 &access);
   void findNeeds();

   Reg source(uint32 r, Reg temporary)
   {
      if (!r) return ZR;
      if (kHost[r] >= 0) return static_cast<Reg>(kHost[r]);
      e.load(temporary, kThis, c.near(&c.P_REG[r]));
      return temporary;
   }
   Reg target(uint32 r, Reg temporary) const { return r && kHost[r] >= 0 ? static_cast<Reg>(kHost[r]) : temporary; }
   void finish(uint32 r, Reg from)
   {
      fixed[r].known = false;
      if (r && kHost[r] < 0) e.store(from, kThis, c.near(&c.P_REG[r]));
   }
   void copy(uint32 r, Reg from) { const Reg to = target(r, from); e.mov(to, from); finish(r, to); }
   void set(uint32 r, uint32 value)
   {
      if (!r) return;
      const Reg to = target(r, 2);
      e.imm(to, value);
      finish(r, to);
      fixed[r] = {true, value};
   }
   bool number(uint32 r, uint32 &value) const { value = r ? fixed[r].value : 0; return !r || fixed[r].known; }

   void keep(const Instruction &i, decltype(flags) from)
   {
      if (i.needSZ) e.readFlags(kFlags);
      if (i.needCY && from != Logic) e.cset(kCarry, from == Addition ? CS : CC);
      flags = from;
   }
   void keepResult(const Instruction &i, Reg value)
   {
      e.alu(Ands, ZR, value, value);
      keep(i, Logic);
   }

   struct Test { enum { Host, NotZero, Zero, Always, Never } kind; Cond host; Reg reg; };
   Test test(uint32 condition);

   void one(const Instruction &i);
   void addNumber(const Instruction &i, uint32 to, uint32 from, uint32 value, bool withFlags, bool subtract = false);
   void shift(const Instruction &i, uint32 op, uint32 by, bool byRegister);
   void multiply(const Instruction &i, bool isSigned);
   void divide(const Instruction &i, bool isSigned);
   void memory(const Instruction &i);
   void edge(uint32 target, int32 clocks, int32 lastop, uint32 guest, uint32 host);
   bool isIdle(const Instruction &last, uint32 &written) const;
   void skipIdle(const Instruction &last, int32 clocks);
   void jumpTo(const Instruction &i);
   void leave(int32 clocks, uint32 pc, int32 lastop, uint32 reason);
   void count(uint32 guest, uint32 host);
};

int32 Recompiler::Compiler::cost(uint32 op, int32 lastop, int32 &access)
{
   access = 1;
   switch (op)
   {
      case MUL: case MULU: return 13;
      case DIV:  return 38;
      case DIVU: return 36;
      case JMP: case JR: case JAL: case BR: return 3;
      case LD_B: case LD_H: return 1 + (lastop < 0 ? 0 : lastop == LASTOP_LD ? 1 : 2);
      case LD_W: return 1 + (lastop < 0 ? 0 : lastop == LASTOP_LD ? 3 : 4);
      case ST_B: case ST_H: return 1 + (lastop == LASTOP_ST ? 1 : 0);
      case ST_W: return 1 + (lastop == LASTOP_ST ? 3 : 0);
      case OUT_B: case OUT_H: return 1 + (lastop == LASTOP_OUT ? 1 : 0);
      case OUT_W: return 1 + (lastop == LASTOP_OUT ? 3 : 0);
      case IN_B: case IN_H: return access = 3;
      case IN_W: return access = 5;
   }
   return 1;
}

/* room: bytes from the first instruction to the end of its memory. */
void Recompiler::Compiler::decode(const uint8 *memory, uint32 room)
{
   uint32 at = 0, exits = 0;
   int32 lastop = 0;
   while (code.size() < kMostInstructions && total < kMostClocks && exits < kMostExits)
   {
      if (at + 2 >= room) { rare = true; break; }
      Instruction i = {};
      i.pc   = b.pc + at;
      i.half = LoadU16_LE((uint16 *)&memory[at]);
      i.op   = operationOf(i.half);
      const uint32 length = i.next() - i.pc;
      if (isForInterpreter(i.op) || at + length >= room) { rare = true; break; }
      if (length == 4) i.second = LoadU16_LE((uint16 *)&memory[at + 2]);

      i.start  = total;
      i.clocks = cost(i.op, lastop, i.access);
      if (i.op == MUL || i.op == MULU || i.op == DIV || i.op == DIVU) lastop = -1;
      else if (isLoad(i.op)) lastop = i.op < IN_B ? LASTOP_LD : LASTOP_IN;
      else if (isStore(i.op)) lastop = i.op < IN_B ? LASTOP_ST : LASTOP_OUT;
      else lastop = i.half >> 9;
      i.lastop = lastop;
      if (code.empty()) b.memoryFirst = looksBack(i.op);
      code.push_back(i);
      total += i.clocks;
      at += length;
      if (i.op >= BV && i.op != NOP && i.op != BR) exits++;
      if (i.op == JMP || i.op == JR || i.op == JAL || i.op == BR) { open = false; break; }
   }
   end = b.pc + at;
   if (!code.empty()) b.last = code.back().start;
   findNeeds();
}

void Recompiler::Compiler::findNeeds()
{
   bool sz = true, cy = true;
   for (size_t n = code.size(); n-- > 0;)
   {
      Instruction &i = code[n];
      i.needSZ = sz;
      i.needCY = cy;
      switch (i.op)
      {
         case ADD: case SUB: case CMP: case SHL: case SHR: case SAR: case ADD_I: case CMP_I: case SHL_I: case SHR_I: case SAR_I: case ADDI:
            sz = cy = false;
            break;
         case MUL: case MULU: case OR: case AND: case XOR: case NOT: case ORI: case ANDI: case XORI:
            sz = false;
            break;
         case SETF:
         {
            const uint32 condition = i.first() & 7;
            if (condition != COND_C && condition != COND_T) sz = true;
            if (condition == COND_C || condition == COND_NH) cy = true;
            break;
         }
         case DIV: case DIVU: /* they can be left to the interpreter */
            sz = cy = true;
            break;
         default:
            if (isLoad(i.op) || isStore(i.op) || (i.op >= BV && i.op != NOP)) sz = cy = true; /* the block can end here */
      }
   }
}

Recompiler::Compiler::Test Recompiler::Compiler::test(uint32 condition)
{
   const bool inverted = condition & 8;
   Test t = {};
   switch (condition & 7)
   {
      case COND_T:
         t.kind = inverted ? Test::Never : Test::Always;
         return t;
      case COND_C:
         if (flags != Addition && flags != Subtraction)
         {
            t.kind = inverted ? Test::Zero : Test::NotZero;
            t.reg  = kCarry;
            return t;
         }
         t.host = flags == Addition ? CS : CC;
         break;
      case COND_NH:
         if (flags != Subtraction)
         {
            e.bits(0, kFlags, 30, 1);
            e.alu(Orr, 0, 0, kCarry);
            t.kind = inverted ? Test::Zero : Test::NotZero;
            t.reg  = 0;
            return t;
         }
         t.host = LS;
         break;
      default:
      {
         static constexpr Cond kConditions[8] = {VS, AL, EQ, AL, MI, AL, LT, LE};
         t.host = kConditions[condition & 7];
         if (flags == Nowhere)
         {
            e.writeFlags(kFlags);
            flags = Logic;
         }
      }
   }
   t.kind = Test::Host;
   if (inverted) t.host = inverse(t.host);
   return t;
}

/* to = from + value; a comparison with `subtract`. */
void Recompiler::Compiler::addNumber(const Instruction &i, uint32 to, uint32 from, uint32 value, bool withFlags, bool subtract)
{
   uint32 known;
   if (!withFlags && number(from, known)) return set(to, known + value);
   Reg x = source(from, 0);
   const Reg out = subtract ? ZR : target(to, 2);
   const auto amount = static_cast<int32>(value);
   if (Emitter::fitsAdd(amount))
   {
      if (x == ZR) e.mov(x = 0, ZR);
      if (amount || withFlags) e.add(out, x, subtract ? -amount : amount, withFlags);
      else e.mov(out, x);
      /* "+ 0" and "- 0" are the same number but not the same carry. */
      if (subtract && !amount) e.at[-1] = 0x71000000 | x << 5 | ZR;
   }
   else
   {
      e.imm(1, value);
      e.alu(withFlags ? Adds : Add, out, x, 1);
   }
   if (!subtract) finish(to, out);
   if (withFlags) keep(i, subtract ? Subtraction : Addition);
}

void Recompiler::Compiler::shift(const Instruction &i, uint32 op, uint32 by, bool byRegister)
{
   const uint32 r = i.other();
   const Reg x = source(r, 0);
   const Reg out = target(r, 2);
   const bool left = op == SHL || op == SHL_I, withSign = op == SAR || op == SAR_I;
   if (!byRegister)
   {
      if (i.needCY)
      {
         if (by) e.bits(kCarry, x, left ? 32 - by : by - 1, 1);
         else e.mov(kCarry, ZR);
      }
      if (left) e.lsl(out, x, by);
      else if (withSign) e.asr(out, x, by);
      else e.lsr(out, x, by);
   }
   else
   {
      const Reg y = source(i.first(), 1);
      if (!i.needCY) e.shift(left ? Lsl : withSign ? Asr : Lsr, out, x, y);
      else
      {
         /* One bit more: the last one that falls out. */
         uint32 field;
         logicalImmediate(31, field);
         e.logic(And, 1, y, field);
         if (left)
         {
            e.shiftX(Lsl, 3, x, 1);
            e.bitsX(kCarry, 3, 32, 1);
            e.mov(out, 3);
         }
         else
         {
            if (withSign) e.sextwX(3, x);
            e.aluX(Orr, 3, ZR, withSign ? 3 : x, 1);
            e.shiftX(withSign ? Asr : Lsr, 3, 3, 1);
            e.bitsX(kCarry, 3, 0, 1);
            e.bitsX(out, 3, 1, 32);
         }
      }
   }
   finish(r, out);
   if (i.needSZ) keepResult(i, out);
   else flags = Nowhere;
}

void Recompiler::Compiler::multiply(const Instruction &i, bool isSigned)
{
   const Reg x = source(i.other(), 0), y = source(i.first(), 1);
   if (isSigned) e.smullX(2, x, y);
   else e.umullX(2, x, y);
   if (i.other() != 30)
   {
      const Reg high = target(30, 3);
      e.bitsX(high, 2, 32, 32);
      finish(30, high);
   }
   copy(i.other(), 2);
   flags = Nowhere;
   if (!i.needSZ) return;
   e.alu(Ands, ZR, 2, 2);
   e.readFlags(kFlags);
   if (isSigned) e.sextwX(3, 2);
   else e.mov(3, 2);
   e.aluX(Subs, ZR, 2, 3);
   e.cset(3, NE);
   e.insert(kFlags, 3, 28, 1);
}

void Recompiler::Compiler::divide(const Instruction &i, bool isSigned)
{
   const Reg x = source(i.other(), 0), y = source(i.first(), 1);
   steps.push_back({e.cbz(y), &i, 0, 0, 0});
   if (isSigned)
   {
      /* The most negative number by -1. */
      uint32 field;
      logicalImmediate(0x80000000, field);
      e.logic(Eor, 2, x, field);
      e.alu(Orn, 2, 2, y);
      steps.push_back({e.cbz(2), &i, 0, 0, 0});
      e.sdiv(2, x, y);
   }
   else e.udiv(2, x, y);
   e.msub(3, 2, y, x);
   copy(30, 3);
   copy(i.other(), 2);
   if (i.needSZ) keepResult(i, 2);
   else flags = Nowhere;
}

void Recompiler::Compiler::memory(const Instruction &i)
{
   const bool store = isStore(i.op);
   const uint32 which = i.op & 3, size = which == 0 ? 1 : which == 1 ? 2 : 4;
   const uint32 base = i.first(), r = i.other(), offset = sign_16(i.second);
   Memory_ m = {};
   m.i = &i;
   m.address = 0;
   m.value   = store ? source(r, 2) : target(r, 2);
   m.slow    = c.Slow[(store ? 3 : 0) + (size == 1 ? 0 : size == 2 ? 1 : 2)];

   uint32 known;
   if (number(base, known))
   {
      known = (known + offset) & ~(size - 1);
      m.known = true;
      m.at    = known;
      e.imm(0, known);
   }
   else
   {
      Reg from = source(base, 0);
      if (offset)
      {
         if (Emitter::fitsAdd(static_cast<int32>(offset))) e.add(0, from, static_cast<int32>(offset));
         else
         {
            e.imm(1, offset);
            e.alu(Add, 0, from, 1);
         }
         from = 0;
      }
      if (size > 1)
      {
         uint32 field;
         logicalImmediate(~(size - 1), field);
         e.logic(And, 0, from, field);
         from = 0;
      }
      m.address = from;
   }
   e.lsr(1, m.address, 16);
   e.entryX(1, store ? kWrite : kRead, 1);
   m.from[0] = e.cbzX(1);
   if (store)
   {
      if (c.CodeMap)
      {
         e.bits(3, m.address, 7, 9);
         e.loadX(kPc, kThis, c.near(&c.CodeMap));
         e.memory(Ldrb, 3, kPc, 3);
         m.from[1] = e.cbnz(3);
      }
      e.memory(size == 1 ? Strb : size == 2 ? Strh : Str, m.value, 1, m.address);
      if (!marked) e.storeX(kThis, kThis, c.near(&c.wrote));
      marked = true;
   }
   else
   {
      const bool plain = i.op >= IN_B;
      e.memory(size == 1 ? (plain ? Ldrb : Ldrsb) : size == 2 ? (plain ? Ldrh : Ldrsh) : Ldr, m.value, 1, m.address);
      marked = false;
   }
   m.back = e.at;
   if (!store) finish(r, m.value);
   flags = Nowhere;
   accesses.push_back(m);
}

void Recompiler::Compiler::one(const Instruction &i)
{
   const uint32 from = i.first(), to = i.other(), number_ = sign_5(from);
   uint32 field;
   if (i.op >= BV)
   {
      if (i.op == NOP) return;
      const uint32 place = i.pc + (sign_9(i.half & 0x1FF) & ~1u);
      if (i.op == BR)
      {
         if (place == b.pc) skipIdle(i, i.start + 3);
         return edge(place, i.start + 3, i.lastop, 0, 0);
      }
      const Test t = test(i.op - BV);
      uint32 *jump = t.kind == Test::Host ? e.bcond(t.host) : t.kind == Test::Zero ? e.cbz(t.reg) : e.cbnz(t.reg);
      taken.push_back({jump, &i, place, i.start + 3, static_cast<uint32>(e.at - b.body) - counting});
      return;
   }
   if (isLoad(i.op) || isStore(i.op)) return memory(i);
   switch (i.op)
   {
      case MOV:
      {
         uint32 value;
         if (number(from, value)) return set(to, value);
         if (to) copy(to, source(from, 2));
         return;
      }
      case ADD: case SUB: case CMP:
      {
         const Reg x = source(to, 0), y = source(from, 1);
         const Reg out = i.op == CMP ? ZR : target(to, 2);
         const bool withFlags = i.needSZ || i.needCY;
         e.alu(i.op == ADD ? (withFlags ? Adds : Add) : withFlags || i.op == CMP ? Subs : Sub, out, x, y);
         if (i.op != CMP) finish(to, out);
         if (withFlags) keep(i, i.op == ADD ? Addition : Subtraction);
         else flags = Nowhere;
         return;
      }
      case OR: case AND: case XOR: case NOT:
      {
         const Reg y = source(from, 1), x = i.op == NOT ? static_cast<Reg>(ZR) : source(to, 0);
         const Reg out = target(to, 2);
         if (i.op == AND && i.needSZ)
         {
            e.alu(Ands, out, x, y);
            finish(to, out);
            return keep(i, Logic);
         }
         e.alu(i.op == OR ? Orr : i.op == AND ? And : i.op == XOR ? Eor : Orn, out, x, y);
         finish(to, out);
         if (i.needSZ) keepResult(i, out);
         else flags = Nowhere;
         return;
      }
      case SHL: case SHR: case SAR: return shift(i, i.op, 0, true);
      case SHL_I: case SHR_I: case SAR_I: return shift(i, i.op, from, false);
      case MUL: return multiply(i, true);
      case MULU: return multiply(i, false);
      case DIV: return divide(i, true);
      case DIVU: return divide(i, false);
      case MOV_I: return set(to, number_);
      case ADD_I: return addNumber(i, to, to, number_, i.needSZ || i.needCY);
      case CMP_I:
         if (i.needSZ || i.needCY) addNumber(i, 0, to, number_, true, true);
         return;
      case MOVEA: return addNumber(i, to, from, sign_16(i.second), false);
      case ADDI: return addNumber(i, to, from, sign_16(i.second), i.needSZ || i.needCY);
      case MOVHI:
      {
         uint32 value;
         if (number(from, value)) return set(to, value + (i.second << 16));
         const Reg x = source(from, 0), out = target(to, 2);
         e.imm(1, i.second << 16);
         e.alu(Add, out, x, 1);
         return finish(to, out);
      }
      case ORI: case ANDI: case XORI:
      {
         uint32 value;
         const uint32 with = i.second;
         const bool known = number(from, value);
         if (known)
         {
            value = i.op == ORI ? value | with : i.op == ANDI ? value & with : value ^ with;
            if (!i.needSZ) return set(to, value);
         }
         const Reg x = source(from, 0), out = target(to, 2);
         const Alu op = i.op == ORI ? Orr : i.op == ANDI ? And : Eor;
         if (logicalImmediate(with, field) && x != ZR) e.logic(op, out, x, field);
         else
         {
            e.imm(1, with);
            e.alu(op, out, x, 1);
         }
         finish(to, out);
         if (i.needSZ) keepResult(i, out);
         else flags = Nowhere;
         return;
      }
      case SETF:
      {
         const Test t = test(from & 15);
         if (!to) return;
         const Reg out = target(to, 2);
         if (t.kind == Test::Host) e.cset(out, t.host);
         else if (t.kind == Test::NotZero) e.mov(out, t.reg);
         else if (t.kind == Test::Zero)
         {
            logicalImmediate(1, field);
            e.logic(Eor, out, t.reg, field);
         }
         else return set(to, t.kind == Test::Always);
         return finish(to, out);
      }
      case JMP: return jumpTo(i);
      case JAL: case JR:
         if (i.op == JAL) set(31, i.pc + 4);
      {
         const uint32 place = i.pc + (sign_26((i.half & 0x3FF) << 16 | i.second) & ~1u);
         if (place == b.pc) skipIdle(i, i.start + 3);
         return edge(place, i.start + 3, i.lastop, 0, 0);
      }
   }
}

void Recompiler::Compiler::count(uint32 guest, uint32 host)
{
   if (!c.Counts_ || c.Counts.size() == c.Counts.capacity()) return;
   c.Counts.push_back({0, guest, host, b.pc});
   const uint32 *before = e.at;
   e.immX(0, reinterpret_cast<uint64>(&c.Counts.back().count));
   e.loadX(1, 0, 0);
   e.word(0x91000421); /* add x1, x1, #1 */
   e.storeX(1, 0, 0);
   counting += static_cast<uint32>(e.at - before);
}

/* guest, host: instructions until here, if not all there are. */
void Recompiler::Compiler::edge(uint32 target, int32 clocks, int32 lastop, uint32 guest, uint32 host)
{
   count(guest ? guest : static_cast<uint32>(code.size()), (host ? host : static_cast<uint32>(e.at - b.body) - counting) + 3);
   Edge way = {};
   way.clocks   = clocks - b.last;
   way.target   = target;
   way.ordinary = lastop >= 0 && lastop < LASTOP_LD;
   way.time     = e.at;
   e.add(kLeft, kLeft, -way.clocks, true);
   way.undo = e.bcond(LE); /* aimed below */
   way.jump = e.b();
   way.cold = reinterpret_cast<uint32 *>(static_cast<intptr_t>(lastop));
   pending.push_back(static_cast<uint32>(c.Edges.size()));
   c.Edges.push_back(way);
}

/* Whether going from `last` back to the start of the block does the same again until an event changes something: no writes,
 * and nothing is used that the round before left behind. written: registers it writes, 1: r1 and so on. */
bool Recompiler::Compiler::isIdle(const Instruction &last, uint32 &written) const
{
   uint32 used = 0, twice = 0;
   bool sz = false, cy = false, oldFlags = false;
   written = 0;
   for (const Instruction *i = code.data(); i <= &last; i++)
   {
      uint32 reads = 0, writes = 0;
      bool setsSZ = false, setsCY = false;
      const auto looksAt = [&](uint32 condition) {
         condition &= 7;
         if (condition == COND_T) return;
         if (condition != COND_C && !sz) oldFlags = true;
         if ((condition == COND_C || condition == COND_NH) && !cy) oldFlags = true;
      };
      const uint32 from = 1u << i->first(), to = 1u << i->other();
      if (i->op >= BV)
      {
         if (i->op != NOP) looksAt(i->op - BV);
      }
      else if (isLoad(i->op)) reads = from, writes = to;
      else switch (i->op)
      {
         case ADD: case SUB: case SHL: case SHR: case SAR:
            reads = from | to, writes = to, setsSZ = setsCY = true;
            break;
         case CMP:
            reads = from | to, setsSZ = setsCY = true;
            break;
         case CMP_I:
            reads = to, setsSZ = setsCY = true;
            break;
         case ADD_I: case SHL_I: case SHR_I: case SAR_I:
            reads = writes = to, setsSZ = setsCY = true;
            break;
         case ADDI:
            reads = from, writes = to, setsSZ = setsCY = true;
            break;
         case OR: case AND: case XOR:
            reads = from | to, writes = to, setsSZ = true;
            break;
         case NOT: case ORI: case ANDI: case XORI:
            reads = from, writes = to, setsSZ = true;
            break;
         case MOV: case MOVEA: case MOVHI:
            reads = from, writes = to;
            break;
         case MOV_I:
            writes = to;
            break;
         case SETF:
            looksAt(i->first());
            writes = to;
            break;
         case JR:
            break;
         default:
            return false;
      }
      used |= reads & ~written;
      twice |= writes & written;
      written |= writes;
      sz = sz || setsSZ;
      cy = cy || setsCY;
   }
   if (oldFlags || (used & written & ~1u)) return false;
   /* Where it reads must be known in the end as well. */
   for (const Memory_ &m : accesses)
      if (m.i <= &last && !m.known && (twice >> m.i->first() & 1)) return false;
   for (const Memory_ &m : accesses)
      if (m.i <= &last && m.known && !c.ReadPages[m.at >> 16]) return false;
   return true;
}

/* A loop that waits: of the rounds that would fit before the next event only the last one is left to do. Chips can answer
 * differently every time, so nothing is skipped when one of them was read. */
void Recompiler::Compiler::skipIdle(const Instruction &last, int32 clocks)
{
   uint32 written;
   if (!isIdle(last, written)) return;
   const uint32 *from = e.at;
   std::vector<uint32 *> chips;
   for (const Memory_ &m : accesses)
   {
      if (m.i > &last || m.known) continue;
      e.imm(1, sign_16(m.i->second));
      e.alu(Add, 0, source(m.i->first(), 0), 1);
      e.lsr(0, 0, 16);
      e.entryX(0, kRead, 0);
      chips.push_back(e.cbzX(0));
   }
   e.add(0, kLeft, -1);
   e.imm(1, static_cast<uint32>(clocks));
   e.udiv(2, 0, 1);
   e.msub(kLeft, 2, 1, 0);
   e.add(kLeft, kLeft, 1);
   for (uint32 *jump : chips) Emitter::aim(jump, e.at);
   counting += static_cast<uint32>(e.at - from);
}

void Recompiler::Compiler::leave(int32 clocks, uint32 pc, int32 lastop, uint32 reason)
{
   if (b.last != clocks) e.add(kLeft, kLeft, b.last - clocks);
   e.imm(kPc, pc);
   e.imm(kLastop, static_cast<uint32>(lastop));
   e.imm(2, reason);
   e.b(c.Leave);
}

void Recompiler::Compiler::jumpTo(const Instruction &i)
{
   count(static_cast<uint32>(code.size()), static_cast<uint32>(e.at - b.body) - counting + 13);
   uint32 field;
   logicalImmediate(~1u, field);
   e.logic(And, kPc, source(i.first(), 0), field);
   e.add(kLeft, kLeft, b.last - (i.start + 3));
   e.imm(kLastop, static_cast<uint32>(i.lastop));
   e.bits(1, kPc, 1, 12);
   e.loadX(2, kThis, c.near(&c.Hot.jumps));
   e.aluX(Add, 1, 2, 1, 4);
   e.loadPairX(2, 3, 1, 0);
   e.aluX(Subs, ZR, 2, kPc);
   uint32 *other = e.bcond(NE);
   e.jump(3);
   Emitter::aim(other, e.at);
   e.imm(2, kJump);
   e.b(c.Leave);
}

void Recompiler::Compiler::write()
{
   b.entry = e.at;
   e.add(kLeft, kLeft, -b.last, true);
   uint32 *late = e.bcond(LE);
   b.body = e.at;
   for (const Instruction &i : code) one(i);
   const Instruction &last = code.back();
   if (rare)
   {
      count(static_cast<uint32>(code.size()), static_cast<uint32>(e.at - b.body) - counting + 5);
      leave(total, end, last.lastop, kStep);
   }
   else if (open) edge(end, total, last.lastop, 0, 0);

   for (const Exit &x : taken)
   {
      Emitter::aim(x.from, e.at);
      if (x.target == b.pc) skipIdle(*x.i, x.clocks);
      edge(x.target, x.clocks, x.i->lastop, static_cast<uint32>(x.i - code.data()) + 1, x.host);
   }

   /* What seldom runs. */
   Emitter::aim(late, e.at);
   e.add(kLeft, kLeft, b.last);
   e.imm(kPc, b.pc);
   e.imm(2, kTime);
   e.b(c.Leave);
   for (const Exit &x : steps)
   {
      Emitter::aim(x.from, e.at);
      leave(x.i->start, x.i->pc, 0, kStep); /* these do not care what ran before */
   }
   for (const Memory_ &m : accesses)
   {
      const Instruction &i = *m.i;
      const bool store = isStore(i.op);
      for (uint32 *from : m.from)
         if (from) Emitter::aim(from, e.at);
      if (store) e.mov(1, m.value);
      e.mov(0, m.address);
      e.imm(2, static_cast<uint32>(b.last - (i.start + i.access)));
      e.imm(3, i.next());
      e.bl(m.slow);
      if (i.op == LD_B) e.sbfm(m.value, 0, 0, 7);
      else if (i.op == LD_H) e.sbfm(m.value, 0, 0, 15);
      else if (!store) e.mov(m.value, 0);
      e.cbz(1, m.back);
      if (!store && i.other() && kHost[i.other()] < 0) e.store(m.value, kThis, c.near(&c.P_REG[i.other()]));
      leave(i.start + i.clocks, i.next(), i.lastop, kTime);
   }
   for (const uint32 index : pending)
   {
      Edge &way = c.Edges[index];
      const auto lastop = static_cast<int32>(reinterpret_cast<intptr_t>(way.cold));
      way.cold = e.at;
      Emitter::aim(way.undo, e.at);
      Emitter::aim(way.jump, e.at);
      way.undo = e.at;
      e.add(kLeft, kLeft, 0);
      e.imm(kPc, way.target);
      e.imm(kLastop, static_cast<uint32>(lastop));
      e.imm(3, index);
      e.imm(2, kLink);
      e.b(c.Leave);
   }
}

Recompiler::Recompiler(const vb::CpuBus &bus) : V810(bus)
{
   void *memory = mmap(nullptr, kCodeSize, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
   if (memory == MAP_FAILED) return;
   Code = static_cast<uint32 *>(memory);

   ReadPages.resize(65536);
   WritePages.resize(65536);
   for (uint64 page = 0; page < 65536; page++)
   {
      const auto &region = Bus.region[page >> 8 & 7];
      if (!region.base) continue;
      ReadPages[page] = region.base - ((page << 16) & ~(uint64)region.mask);
      if (region.writable) WritePages[page] = ReadPages[page];
   }
   Jumps.resize(kJumps);
   Hot.jumps = Jumps.data();
   Changes.resize(512);
   if (Counts_) Counts.reserve(1u << 18);
   makeCommonCode();
   flush();
}

Recompiler::~Recompiler()
{
   if (Code) munmap(Code, kCodeSize);
}

void Recompiler::makeCommonCode()
{
   Emitter &e = Emit;
   e.at = Code;
   const auto guests = [&](bool load, bool all) {
      for (int r = 1; r < 32; r++)
         if (kHost[r] >= 0 && (all || !isKeptByCalls(kHost[r])))
            load ? e.load(static_cast<Reg>(kHost[r]), kThis, near(&P_REG[r])) : e.store(static_cast<Reg>(kHost[r]), kThis, near(&P_REG[r]));
   };

   Enter = reinterpret_cast<uint32 (*)(Recompiler *, const uint32 *)>(e.at);
   e.word(0xD10183FF); /* sub sp, sp, #96 */
   for (Reg r = 19; r < 31; r += 2) e.storePairX(r, r + 1, SP, static_cast<int>(r - 19) * 8);
   e.movX(kThis, 0);
   e.immX(kRead, reinterpret_cast<uint64>(ReadPages.data()));
   e.immX(kWrite, reinterpret_cast<uint64>(WritePages.data()));
   guests(true, true);
   e.load(0, kThis, near(&S_REG[PSW]));
   e.imm(kFlags, 0);
   constexpr struct { unsigned from, to; } kBits[] = {{0, 30}, {1, 31}, {2, 28}}; /* Z, S, OV */
   for (const auto &bit : kBits)
   {
      e.bits(2, 0, bit.from, 1);
      e.insert(kFlags, 2, bit.to, 1);
   }
   e.bits(kCarry, 0, 3, 1);
   e.load(2, kThis, near(&nextEvent));
   e.load(3, kThis, near(&clock));
   e.alu(Sub, kLeft, 2, 3);
   e.load(kLastop, kThis, near(&lastop));
   e.jump(1);

   Leave = e.at;
   e.store(kPc, kThis, near(&Hot.pc));
   e.store(kLastop, kThis, near(&lastop));
   e.store(2, kThis, near(&Hot.reason));
   e.store(3, kThis, near(&Hot.edge));
   e.load(0, kThis, near(&nextEvent));
   e.alu(Sub, 0, 0, kLeft);
   e.store(0, kThis, near(&clock));
   guests(false, true);
   uint32 field;
   e.load(0, kThis, near(&S_REG[PSW]));
   logicalImmediate(~15u, field);
   e.logic(And, 0, 0, field);
   for (const auto &bit : kBits)
   {
      e.bits(1, kFlags, bit.to, 1);
      e.aluLsl(Orr, 0, 0, 1, bit.from);
   }
   e.aluLsl(Orr, 0, 0, kCarry, 3);
   e.store(0, kThis, near(&S_REG[PSW]));
   for (Reg r = 19; r < 31; r += 2) e.loadPairX(r, r + 1, SP, static_cast<int>(r - 19) * 8);
   e.word(0x910183FF); /* add sp, sp, #96 */
   e.ret();

   /* w0: address, w1: value, w2: clocks from the access to the start of the last instruction, w3: the next instruction. */
   Answer (*const functions[])(Recompiler *, uint32, int32, uint32, int32, uint32) = {slowRead8, slowRead16, slowRead32, slowWrite8, slowWrite16, slowWrite32};
   for (size_t n = 0; n < std::size(functions); n++)
   {
      Slow[n] = e.at;
      /* A window needs no function. */
      const bool store = n >= 3;
      const unsigned size = n % 3;
      for (const auto &window : Bus.window)
      {
         if (!window.size) continue;
         constexpr Mem kLoads[] = {Ldrb, Ldrh, Ldr}, kStores[] = {Strb, Strh, Str};
         e.imm(16, window.from);
         e.alu(Sub, 16, 0, 16);
         e.imm(17, window.size);
         e.alu(Subs, ZR, 16, 17);
         uint32 *elsewhere = e.bcond(CS);
         e.immX(17, reinterpret_cast<uint64>(window.base));
         if (!store) e.memory(kLoads[size], 0, 17, 16);
         else
         {
            e.aluX(Add, 16, 17, 16);
            e.memory(kLoads[size], 17, 16, ZR);
            e.memory(kStores[size], 1, 16, ZR);
            e.alu(Eor, 17, 17, 1);
            e.lsl(17, 17, size == 0 ? 24 : size == 1 ? 16 : 0);
            uint32 *same = e.cbz(17);
            e.immX(16, reinterpret_cast<uint64>(window.changes));
            e.loadX(17, 16, 0);
            e.word(0x91000631); /* add x17, x17, #1 */
            e.storeX(17, 16, 0);
            Emitter::aim(same, e.at);
            e.storeX(kThis, kThis, near(&wrote));
         }
         e.mov(1, ZR);
         e.ret();
         Emitter::aim(elsewhere, e.at);
      }
      e.word(0xF81F0FFE); /* str x30, [sp, #-16]! */
      guests(false, true);
      e.mov(5, 1);
      e.mov(1, 0);
      e.movX(0, kThis);
      e.mov(4, kLeft);
      e.immX(kPc, reinterpret_cast<uint64>(functions[n]));
      e.call(kPc);
      guests(true, false);
      e.load(kLeft, kThis, near(&Hot.left));
      e.word(0xF84107FE); /* ldr x30, [sp], #16 */
      e.ret();
   }
   CodeStart = e.at;
   __builtin___clear_cache(reinterpret_cast<char *>(Code), reinterpret_cast<char *>(e.at));
}

Recompiler::Work Recompiler::work() const
{
   Work all = Before;
   for (const Path &path : Counts)
   {
      all.guest += path.count * path.guest;
      all.host += path.count * path.host;
      all.blocks += path.count;
   }
   return all;
}

void Recompiler::flush()
{
   Before = work();
   Emit.at = CodeStart;
   Blocks.clear();
   for (auto &blocks : InPiece) blocks.clear();
   Edges.clear();
   Counts.clear();
   std::fill(Jumps.begin(), Jumps.end(), Jump{1, nullptr}); /* an odd address: nobody's */
   std::memset(Map, 0, sizeof(Map));
   Flushes++;
}

Recompiler::Block *Recompiler::blockAt(uint32 pc)
{
   const auto found = Blocks.find(pc);
   return found != Blocks.end() ? found->second.get() : compile(pc);
}

Recompiler::Block *Recompiler::compile(uint32 pc)
{
   const auto &region = Bus.region[pc >> 24 & 7];
   if (!region.base) return &Nothing;
   if (region.writable && !CodeMap)
   {
      /* From now on every write looks whether it hits code. */
      flush();
      CodeMap = Map;
   }
   if (static_cast<size_t>(Emit.at - Code) * 4 + kReserve > kCodeSize || Blocks.size() >= kMostBlocks) flush();

   Block &block = *(Blocks[pc] = std::make_unique<Block>());
   block.pc = pc;
   if (!region.writable || Changes[pc >> 7 & 511] <= kManyChanges)
   {
      const uint32 offset = pc & region.mask;
      const uint8 *memory = region.base + offset;
      Compiler compiler(*this, block);
      compiler.decode(memory, region.mask + 1 - offset);
      if (!compiler.empty())
      {
         const uint32 *from = Emit.at;
         compiler.write();
         __builtin___clear_cache(reinterpret_cast<char *>(const_cast<uint32 *>(from)), reinterpret_cast<char *>(Emit.at));
         if (region.writable)
         {
            block.source.resize(compiler.bytes() / 2);
            std::memcpy(block.source.data(), memory, compiler.bytes());
            eachPiece(pc, compiler.bytes(), [&](uint32 piece) {
               InPiece[piece].push_back(pc);
               Map[piece] = 1;
            });
         }
      }
   }
   return &block;
}

void Recompiler::patch(const Edge &edge)
{
   const int32 last = edge.to ? edge.to->last : 0;
   *edge.time = Emitter::addWord(kLeft, kLeft, -(edge.clocks + last), true);
   Emitter::aim(edge.jump, edge.to ? edge.to->body : edge.cold);
   *edge.undo = Emitter::addWord(kLeft, kLeft, last, false);
   __builtin___clear_cache(reinterpret_cast<char *>(edge.time), reinterpret_cast<char *>(edge.jump + 1));
   __builtin___clear_cache(reinterpret_cast<char *>(edge.undo), reinterpret_cast<char *>(edge.undo + 1));
}

/* The block may be the one that runs: its code stays where it is, and the flag makes it stop. */
void Recompiler::kill(uint32 pc)
{
   const auto found = Blocks.find(pc);
   for (const uint32 index : found->second->from)
   {
      Edges[index].to = nullptr;
      patch(Edges[index]);
   }
   Jump &jump = Jumps[pc >> 1 & (kJumps - 1)];
   if (jump.pc == pc) jump = {1, nullptr};
   eachPiece(pc, static_cast<uint32>(found->second->source.size()) * 2, [&](uint32 piece) {
      auto &blocks = InPiece[piece];
      *std::find(blocks.begin(), blocks.end(), pc) = blocks.back();
      blocks.pop_back();
      Map[piece] = !blocks.empty();
   });
   Blocks.erase(found);
   Changes[pc >> 7 & 511]++;
   Killed = true;
}

/* Somebody wrote to plain memory, of which a part may be code: does it still say the same? */
void Recompiler::invalidate(uint32 address, uint32 size)
{
   if (!Code) return;
   const auto &region = Bus.region[address >> 24 & 7];
   if (!region.base) return;
   if (!region.writable) return flush();
   std::vector<uint32> changed;
   const uint32 from = address & region.mask;
   eachPiece(from, std::min(size, region.mask + 1 - from), [&](uint32 piece) {
      for (const uint32 pc : InPiece[piece])
      {
         if ((pc >> 24 & 7) != (address >> 24 & 7)) continue;
         const std::vector<uint16> &source = Blocks[pc]->source;
         const uint32 first = pc & region.mask, bytes = static_cast<uint32>(source.size()) * 2;
         if (from < first + bytes && first < from + size && std::memcmp(source.data(), region.base + first, bytes) &&
             std::find(changed.begin(), changed.end(), pc) == changed.end())
            changed.push_back(pc);
      }
   });
   for (const uint32 pc : changed) kill(pc);
}

void Recompiler::codeWritten(uint32 address) { invalidate(address & ~3u, 4); }

template <typename Access> Recompiler::Answer Recompiler::slow(Recompiler *c, uint32 pc, int32 rest, int32 left, Access access)
{
   c->Hot.pc = pc;
   c->InChip = true;
   v810_timestamp_t time = c->nextEvent - (left + rest);
   const uint32 value = access(time);
   c->InChip = false;
   const int32 now = c->nextEvent - time - rest;
   c->Hot.left = static_cast<uint32>(now);
   const bool stop = now <= 0 || c->IPendingCache || c->Killed;
   c->Killed = false;
   return {value, stop};
}

Recompiler::Answer Recompiler::slowRead8(Recompiler *c, uint32 address, int32 rest, uint32 pc, int32 left, uint32)
{
   return slow(c, pc, rest, left, [&](v810_timestamp_t &time) { return c->Bus.read8(time, address); });
}
Recompiler::Answer Recompiler::slowRead16(Recompiler *c, uint32 address, int32 rest, uint32 pc, int32 left, uint32)
{
   return slow(c, pc, rest, left, [&](v810_timestamp_t &time) { return c->Bus.read16(time, address); });
}
Recompiler::Answer Recompiler::slowRead32(Recompiler *c, uint32 address, int32 rest, uint32 pc, int32 left, uint32)
{
   return slow(c, pc, rest, left, [&](v810_timestamp_t &time) {
      const uint32 low = c->Bus.read16(time, address);
      return low | static_cast<uint32>(c->Bus.read16(time, address | 2)) << 16;
   });
}
Recompiler::Answer Recompiler::slowWrite8(Recompiler *c, uint32 address, int32 rest, uint32 pc, int32 left, uint32 value)
{
   return slow(c, pc, rest, left, [&](v810_timestamp_t &time) {
      if (uint8 *page = c->WritePages[address >> 16])
      {
         page[address] = static_cast<uint8>(value);
         c->Stored(address);
      }
      else c->Bus.write8(time, address, static_cast<uint8>(value));
      return 0u;
   });
}
Recompiler::Answer Recompiler::slowWrite16(Recompiler *c, uint32 address, int32 rest, uint32 pc, int32 left, uint32 value)
{
   return slow(c, pc, rest, left, [&](v810_timestamp_t &time) {
      if (uint8 *page = c->WritePages[address >> 16])
      {
         StoreU16_LE((uint16 *)&page[address], static_cast<uint16>(value));
         c->Stored(address);
      }
      else c->Bus.write16(time, address, static_cast<uint16>(value));
      return 0u;
   });
}
Recompiler::Answer Recompiler::slowWrite32(Recompiler *c, uint32 address, int32 rest, uint32 pc, int32 left, uint32 value)
{
   return slow(c, pc, rest, left, [&](v810_timestamp_t &time) {
      if (uint8 *page = c->WritePages[address >> 16])
      {
         StoreU32_LE((uint32 *)&page[address], value);
         c->Stored(address);
      }
      else
      {
         c->Bus.write16(time, address, value & 0xFFFF);
         c->Bus.write16(time, address | 2, value >> 16);
      }
      return 0u;
   });
}

void Recompiler::interpretSome(int32 steps)
{
   if (!Counts_) return interpret(steps);
   do
   {
      interpret(1);
      Before.interpreted++;
   } while (--steps > 0 && clock < nextEvent);
}

void Recompiler::step()
{
   const uint32 pc = GetPC();
   /* An interrupt, or beyond the end of a memory, from where only the interpreter finds back. */
   if (IPendingCache || PC_ptr != &FastMap[pc >> V810_FAST_MAP_SHIFT][pc]) return interpretSome(1);
   const Block *block = blockAt(pc);
   if (!block->body) return interpretSome(1);
   if (clock + block->last >= nextEvent) return interpretSome(INT32_MAX);
   if (block->memoryFirst && (lastop < 0 || lastop >= LASTOP_LD)) return interpretSome(1);

   Jumps[pc >> 1 & (kJumps - 1)] = {pc, block->entry};
   P_REG[0] = 0;
   Killed   = false;
   Enter(this, block->entry);
   SetPC(Hot.pc);
   if (clock >= nextEvent || IPendingCache) return;

   if (Hot.reason == kStep) return interpretSome(1);
   if (Hot.reason == kLink)
   {
      const uint32 index = Hot.edge, flushes = Flushes;
      Block *to = blockAt(Edges[index].target);
      if (flushes != Flushes || !to->body || Edges[index].to || (to->memoryFirst && !Edges[index].ordinary)) return;
      Edges[index].to = to;
      to->from.push_back(index);
      patch(Edges[index]);
   }
}

/* A place that changed many times, as new parts of the game were loaded there, may be quiet from now on. */
void Recompiler::forget()
{
   for (uint32 &changes : Changes) changes /= 2;
   for (auto i = Blocks.begin(); i != Blocks.end();) i = !i->second->body && Bus.region[i->first >> 24 & 7].writable ? Blocks.erase(i) : std::next(i);
}

void Recompiler::run(EventHandler events)
{
   Running = true;
   if (++Runs % kRunsToForget == 0 && CodeMap) forget();
   while (Running)
   {
      if (!IPendingCache && Halted) clock = nextEvent;
      else
      {
         if (!IPendingCache && in_bstr) interpretSome(1);
         while (clock < nextEvent) step();
      }
      nextEvent = events(clock);
   }
}

std::unique_ptr<vb::Cpu> vb::createRecompiler(const CpuBus &bus)
{
   auto made = std::make_unique<Recompiler>(bus);
   if (!made->ready()) return nullptr;
   return made;
}
