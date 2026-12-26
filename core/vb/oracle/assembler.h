// SPDX-License-Identifier: GPL-3.0-or-later
// Writes V810 programs for the tests.
#pragma once

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace v810 {

enum Op : uint32_t {
  MOV = 0x00, ADD, SUB, CMP, SHL, SHR, JMP, SAR, MUL, DIV, MULU, DIVU, OR, AND, XOR, NOT,
  MOV_I = 0x10, ADD_I, SETF, CMP_I, SHL_I, SHR_I, EI, SAR_I, TRAP, RETI, HALT, LDSR = 0x1C, STSR, DI, BSTR,
  MOVEA = 0x28, ADDI, JR, JAL, ORI, ANDI, XORI, MOVHI,
  LD_B = 0x30, LD_H, LD_W = 0x33, ST_B, ST_H, ST_W = 0x37, IN_B, IN_H, CAXI, IN_W, OUT_B, OUT_H, FPP, OUT_W
};
enum Cond : uint32_t { BV, BL, BE, BNH, BN, BR, BLT, BLE, BNV, BNL, BNE, BH, BP, NOP, BGE, BGT };
enum Fpu : uint32_t { CMPF_S = 0, CVT_WS = 2, CVT_SW, ADDF_S, SUBF_S, MULF_S, DIVF_S, XB, XH, REV, TRNC_SW, MPYHW };
enum Bits : uint32_t { SCH0BSU = 0, SCH0BSD, SCH1BSU, SCH1BSD, ORBSU = 8, ANDBSU, XORBSU, MOVBSU, ORNBSU, ANDNBSU, XORNBSU, NOTBSU };
enum System : uint32_t { EIPC = 0, EIPSW, FEPC, FEPSW, ECR, PSW, PIR, TKCW, CHCW = 24, ADDTRE };

class Assembler {
public:
  explicit Assembler(uint32_t origin) : origin_(origin) {}

  using Label = size_t;
  Label label() { labels_.push_back(~0u); return labels_.size() - 1; }
  Label here() { const Label l = label(); bind(l); return l; }
  void bind(Label l) { labels_[l] = static_cast<uint32_t>(code.size()); }
  uint32_t address() const { return origin_ + static_cast<uint32_t>(code.size()) * 2; }

  /** Two registers, or a five-bit value in place of the source. The target comes last, as in the manuals. */
  void op(Op o, uint32_t source, uint32_t target = 0) { half(o << 10 | (target & 31) << 5 | (source & 31)); }
  void imm(Op o, int32_t value, uint32_t source, uint32_t target) { op(o, source, target); half(value); }
  void load(Op o, int32_t offset, uint32_t base, uint32_t target) { op(o, base, target); half(offset); }
  void store(Op o, uint32_t source, int32_t offset, uint32_t base) { op(o, base, source); half(offset); }
  void fpu(Fpu f, uint32_t source, uint32_t target) { op(FPP, source, target); half(f << 10); }
  void branch(Cond c, Label to) { fixes_.push_back({code.size(), to, false}); half(0x8000 | c << 9); }
  void jump(Op o, Label to) { fixes_.push_back({code.size(), to, true}); half(o << 10); half(0); }
  void nop() { half(0x8000 | NOP << 9); }
  void set(uint32_t target, uint32_t value) {
    const auto low = static_cast<int16_t>(value);
    if (value == static_cast<uint32_t>(low)) return imm(MOVEA, low, 0, target);
    imm(MOVHI, (value - low) >> 16, 0, target);
    if (low) imm(MOVEA, low, target, target);
  }
  void half(uint32_t value) { code.push_back(static_cast<uint16_t>(value)); }

  /** Fills in the jumps. Throws if one is too far: the test itself is wrong then. */
  void finish() {
    for (const Fix &f : fixes_) {
      const int64_t distance = (static_cast<int64_t>(labels_[f.to]) - static_cast<int64_t>(f.at)) * 2;
      if (f.far) {
        code[f.at] |= (distance >> 16) & 0x3FF;
        code[f.at + 1] = static_cast<uint16_t>(distance);
      } else {
        if (distance < -256 || distance > 254) throw std::runtime_error("branch too far");
        code[f.at] |= distance & 0x1FE;
      }
    }
    fixes_.clear();
  }

  std::vector<uint16_t> code;

private:
  struct Fix { size_t at; Label to; bool far; };
  uint32_t origin_;
  std::vector<uint32_t> labels_;
  std::vector<Fix> fixes_;
};

/** The same numbers on every device. */
struct Random {
  uint64_t state;
  explicit Random(uint64_t seed) : state(seed * 0x9E3779B97F4A7C15ull + 0x1234567) { next(); }
  uint32_t next() {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return static_cast<uint32_t>(state >> 32);
  }
  uint32_t below(uint32_t n) { return next() % n; }
  bool chance(uint32_t percent) { return below(100) < percent; }
};

} // namespace v810
