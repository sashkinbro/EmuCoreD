// SPDX-License-Identifier: GPL-3.0-or-later
#include "programs.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "assembler.h"
#include "cpu/fpu.h"

using namespace v810;

namespace {
constexpr uint32_t kRom = 0x07000000, kRam = 0x05000000, kCart = 0x06000000;
constexpr size_t kMemory = 65536, kBehind = 1024, kTimes = 12;
constexpr const char *kKinds[] = {"alu", "memory", "branches", "float", "bits", "system", "mixed", "changing", "waiting", "noise"};

struct Hash {
  uint64_t value = 0xCBF29CE484222325ull;
  void add(uint64_t v) { value = (value ^ v) * 0x100000001B3ull; value ^= value >> 29; }
  void add(const uint8_t *bytes, size_t size) {
    for (size_t i = 0; i + 8 <= size; i += 8) {
      uint64_t v;
      std::memcpy(&v, bytes + i, 8);
      add(v);
    }
  }
};

/** What happens from outside: at these times, in clocks from the start, the interrupt line gets these levels. */
struct Event { int64_t time; int level; };

struct Program {
  uint64_t seed = 0;
  std::string kind;
  uint32_t start = 0;
  std::vector<std::vector<uint16_t>> code; // one entry for each instruction
  std::vector<uint16_t> flat() const {
    std::vector<uint16_t> all;
    for (const auto &c : code) all.insert(all.end(), c.begin(), c.end());
    return all;
  }
  uint32_t registers[32] = {};
  std::vector<Event> events;
  int64_t length = 0;
};

struct Result {
  uint32_t registers[32], system[32], pc;
  int64_t clock;
  uint64_t ram, cart, chips, events;
  std::vector<uint8_t> state;
};

/** The world around one processor. */
struct World {
  std::vector<uint8_t> rom, ram, cart, video;
  uint64_t changes = 0;
  vb::Cpu *cpu = nullptr;
  int64_t base = 0; // clocks taken off so far
  Hash chips, events;
  uint32_t counter = 0;
  const std::vector<Event> *schedule = nullptr;
  size_t next = 0;
  int64_t end = 0;
  bool done = false;
  Random *cuts = nullptr; // extra stops
  uint32_t longest = 0;
} world;

void seen(v810_timestamp_t clock, uint32_t address, uint32_t value) {
  world.chips.add(static_cast<uint64_t>(world.base + clock) << 32 ^ address);
  world.chips.add(static_cast<uint64_t>(world.cpu->pc()) << 32 ^ value);
  const uint32_t *r = world.cpu->registers();
  for (int i = 1; i < 32; ++i)
    if (i < 26 || i > 30) world.chips.add(r[i]); // these move during a bit string instruction
}
uint32_t chipValue(v810_timestamp_t &clock, uint32_t address) {
  seen(clock, address, 0);
  if (address & 4) clock += address >> 3 & 3; // some chips make the processor wait
  if ((address & 0x70) == 0x70) world.cpu->setInterrupt(-1); // and some take their interrupt back
  return static_cast<uint32_t>((address ^ ++world.counter * 0x9E3779B1u) * 2654435761u >> 9);
}
/** The memory of a chip, in two parts. */
constexpr uint32_t kWindows[][2] = {{0x00004000, 0x8000}, {0x01000000, 0x2000}};
uint8_t *inWindow(uint32_t address) {
  address &= 0x07FFFFFF;
  if (address - kWindows[0][0] < kWindows[0][1]) return &world.video[address - kWindows[0][0]];
  return address - kWindows[1][0] < kWindows[1][1] ? &world.video[kWindows[0][1] + address - kWindows[1][0]] : nullptr;
}
void put(uint8_t *at, uint8_t value) {
  world.changes += *at != value;
  *at = value;
}
uint8_t read8(v810_timestamp_t &clock, uint32_t address) {
  if (const uint8_t *at = inWindow(address)) return *at;
  return static_cast<uint8_t>(chipValue(clock, address));
}
uint16_t read16(v810_timestamp_t &clock, uint32_t address) {
  if (const uint8_t *at = inWindow(address)) return static_cast<uint16_t>(at[0] | at[1] << 8);
  return static_cast<uint16_t>(chipValue(clock, address));
}
void write8(v810_timestamp_t &clock, uint32_t address, uint8_t value) {
  if (uint8_t *at = inWindow(address)) return put(at, value);
  seen(clock, address, value);
  if ((address & 0x1C) == 0x1C) clock += 2;
  if ((address & 0x60) == 0x60) world.cpu->setInterrupt(static_cast<int>(value & 7) - 1);
}
void write16(v810_timestamp_t &clock, uint32_t address, uint16_t value) {
  if (uint8_t *at = inWindow(address)) return put(at, static_cast<uint8_t>(value)), put(at + 1, static_cast<uint8_t>(value >> 8));
  write8(clock, address, 0);
  world.chips.add(value);
}

v810_timestamp_t onEvent(v810_timestamp_t clock) {
  const int64_t now = world.base + clock;
  while (world.next < world.schedule->size() && (*world.schedule)[world.next].time <= now) {
    world.events.add(static_cast<uint64_t>(now) << 32 ^ world.cpu->pc());
    for (int i = 1; i < 32; ++i) world.events.add(static_cast<uint64_t>(world.cpu->registers()[i]) << 32 ^ world.cpu->systemRegisters()[i]);
    world.cpu->setInterrupt((*world.schedule)[world.next++].level);
  }
  int64_t due = world.next < world.schedule->size() ? (*world.schedule)[world.next].time : world.end;
  due = std::min(due, world.end);
  if (now >= world.end) {
    world.done = true;
    world.cpu->stop();
    return clock + 1;
  }
  if (world.cuts) {
    if (world.cuts->chance(60)) world.cpu->stop();
    due = std::min(due, now + 1 + world.cuts->below(world.longest));
  }
  return static_cast<v810_timestamp_t>(due - world.base);
}

std::vector<uint8_t> stateOf(vb::Cpu &cpu) {
  StateMem count{};
  count.fixed = 1;
  cpu.stateAction(&count, 0, 0);
  std::vector<uint8_t> bytes(count.len);
  StateMem st{};
  st.data = bytes.data();
  st.malloced = count.len;
  st.fixed = 1;
  cpu.stateAction(&st, 0, 0);
  return bytes;
}
bool load(vb::Cpu &cpu, std::vector<uint8_t> &bytes) {
  StateMem st{};
  st.data = bytes.data();
  st.len = static_cast<uint32_t>(bytes.size());
  return cpu.stateAction(&st, 1, 0) != 0;
}

/** cuts: in pieces. other: taken over by one of these at a save state, there and back. */
Result run(const Program &p, MakeCpu make, uint64_t cuts, MakeCpu other) {
  static std::vector<uint8_t> romStart, ramStart;
  if (romStart.empty()) {
    Random random(4242);
    romStart.resize(kMemory + kBehind);
    ramStart.resize(kMemory + kBehind);
    for (size_t i = 0; i < kMemory; ++i) romStart[i] = random.next(), ramStart[i] = random.chance(60) ? random.next() : 0;
    for (size_t vector = kMemory - 0x200; vector < kMemory; vector += 16) {
      Assembler back(0);
      if (vector >= kMemory - 0x100) { // an exception: past the instruction that raised it
        back.op(STSR, EIPC, 1);
        back.op(ADD_I, 2, 1);
        back.op(LDSR, EIPC, 1);
      } else {
        back.op(ADD_I, 1, 2); // an interrupt can be seen in a register
      }
      back.op(RETI, 0);
      back.finish();
      std::memcpy(&romStart[vector], back.code.data(), back.code.size() * 2);
    }
  }
  world.rom = romStart;
  world.ram = ramStart;
  world.cart = ramStart;
  world.video.assign(ramStart.begin(), ramStart.begin() + kWindows[0][1] + kWindows[1][1]);
  world.changes = 0;
  const std::vector<uint16_t> code = p.flat();
  std::memcpy(((p.start >> 24) == 5 ? world.ram : world.rom).data() + (p.start & 0xFFFF), code.data(), code.size() * 2);
  vb::CpuBus bus;
  bus.region[5] = {world.ram.data(), 0xFFFF, true};
  bus.region[6] = {world.cart.data(), 0xFFFF, true};
  bus.region[7] = {world.rom.data(), 0xFFFF, false};
  bus.window[0] = {kWindows[0][0], kWindows[0][1], world.video.data(), &world.changes};
  bus.window[1] = {kWindows[1][0], kWindows[1][1], world.video.data() + kWindows[0][1], &world.changes};
  bus.read8 = read8;
  bus.read16 = read16;
  bus.write8 = write8;
  bus.write16 = write16;

  Random random(cuts);
  world.base = 0;
  world.chips = world.events = {};
  world.counter = 0;
  world.schedule = &p.events;
  world.next = 0;
  world.end = p.length;
  world.done = false;
  world.cuts = cuts ? &random : nullptr;
  world.longest = cuts ? (random.chance(30) ? 3 : random.chance(50) ? 40 : 900) : 0;

  std::unique_ptr<vb::Cpu> cpu = make(bus);
  world.cpu = cpu.get();
  cpu->reset();
  for (int i = 1; i < 32; ++i) cpu->setRegister(i, p.registers[i]);
  cpu->setPc(p.start);
  cpu->clock = 0;
  cpu->nextEvent = 0;
  bool mine = true;
  while (!world.done) {
    cpu->run(onEvent);
    if (!cuts) continue;
    const v810_timestamp_t clock = cpu->clock;
    if (random.chance(20)) {
      cpu->rebase(clock);
      world.base += clock;
    }
    if (random.chance(5)) {
      std::vector<uint8_t> state = stateOf(*cpu);
      const v810_timestamp_t at = cpu->clock;
      mine = !mine;
      std::unique_ptr<vb::Cpu> another = (mine ? make : other)(bus);
      another->reset();
      another->clock = at;
      if (!load(*another, state)) puts("a state was refused");
      cpu = std::move(another);
      world.cpu = cpu.get();
    }
  }
  Result r{};
  std::memcpy(r.registers, cpu->registers(), sizeof(r.registers));
  r.registers[0] = 0;
  std::memcpy(r.system, cpu->systemRegisters(), sizeof(r.system));
  r.pc = cpu->pc();
  r.clock = world.base + cpu->clock;
  Hash ram, cart;
  ram.add(world.ram.data(), kMemory);
  cart.add(world.cart.data(), kMemory);
  cart.add(world.video.data(), world.video.size());
  cart.add(world.changes != 0); // how often depends on how it is written
  r.ram = ram.value;
  r.cart = cart.value;
  r.chips = world.chips.value;
  r.events = world.events.value;
  cpu->setRegister(0, 0);
  r.state = stateOf(*cpu);
  return r;
}

std::string difference(const Result &a, const Result &b) {
  char text[160];
  for (int i = 0; i < 32; ++i)
    if (a.registers[i] != b.registers[i]) return snprintf(text, sizeof(text), "r%d %08X, not %08X", i, b.registers[i], a.registers[i]), text;
  for (int i = 0; i < 32; ++i)
    if (a.system[i] != b.system[i]) return snprintf(text, sizeof(text), "system register %d %08X, not %08X", i, b.system[i], a.system[i]), text;
  if (a.clock != b.clock) return snprintf(text, sizeof(text), "clock %lld, not %lld", (long long)b.clock, (long long)a.clock), text;
  if (a.pc != b.pc) return snprintf(text, sizeof(text), "pc %08X, not %08X", b.pc, a.pc), text;
  if (a.ram != b.ram || a.cart != b.cart) return "memory";
  if (a.chips != b.chips) return "accesses to the chips";
  if (a.events != b.events) return "where events came";
  if (a.state != b.state) return "save state";
  return {};
}

constexpr uint32_t kInteresting[] = {0, 1, 2, 3, 31, 32, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000, 0x80000001,
                                     0xFFFFFFFE, 0xFFFFFFFF, 0xFFFF8000, 0x55555555, 0xAAAAAAAA};
constexpr uint32_t kFloats[] = {0x00000000, 0x80000000, 0x3F800000, 0xBF800000, 0x00800000, 0x80800000, 0x00800001, 0x7F7FFFFF, 0xFF7FFFFF,
                                0x00000001, 0x807FFFFF, 0x7F800000, 0xFF800000, 0x7FC00000, 0x7F800001, 0x4EFFFFFF, 0x4F000000, 0xCF000000,
                                0xCF000001, 0x3F000000, 0x3EFFFFFF, 0x3FC00000, 0x4B000001, 0x33800000, 0x3F7FFFFF, 0x3F800001, 0x20000000,
                                0x5F000000, 0x1F800000, 0x41200000};
uint32_t anyNumber(Random &random) {
  const uint32_t kind = random.below(4);
  return kind == 0 ? kInteresting[random.below(std::size(kInteresting))] : kind == 1 ? random.below(64) : random.next();
}
uint32_t anyFloat(Random &random) {
  const uint32_t kind = random.below(10);
  if (kind < 2) return kFloats[random.below(std::size(kFloats))];
  if (kind < 8) return (random.next() & 0x807FFFFF) | (110 + random.below(40)) << 23;
  if (kind == 8) return (random.next() & 0x807FFFFF) | (1 + random.below(254)) << 23;
  return random.next();
}

/** r8 to r15 point into memory and to chips; r3 to r7 count loops. */
class Writer {
public:
  Writer(Program &p, Random &random) : p_(p), random_(random) {}

  void write(size_t instructions) {
    for (int i = 1; i < 32; ++i) p_.registers[i] = p_.kind == "float" ? anyFloat(random_) : anyNumber(random_);
    for (int i = 8; i < 16; ++i) p_.registers[i] = place();
    if (p_.kind != "noise" && random_.chance(80)) add([&](Assembler &a) { a.op(LDSR, PSW, 0); });
    while (p_.code.size() < instructions) {
      std::string kind = p_.kind;
      if (kind == "mixed" || kind == "changing") {
        static constexpr const char *kMixed[] = {"alu", "alu", "memory", "memory", "branches", "float", "bits", "system"};
        kind = kMixed[random_.below(std::size(kMixed))];
      } else if (random_.chance(25)) {
        kind = random_.chance(60) ? "alu" : random_.chance(60) ? "branches" : "memory";
      }
      if (p_.kind == "noise") add([&](Assembler &a) { a.half(random_.next()); });
      else if (p_.kind == "changing" && random_.chance(20)) random_.chance(70) ? replaceAhead() : replaceAndJump();
      else if (kind == "memory" && instructions > 12 && random_.chance(2)) for (int i = 0; i < 60; ++i) memory(); // longer than a block
      else if (kind == "alu") alu();
      else if (kind == "memory") memory();
      else if (kind == "branches") branches();
      else if (kind == "float") floats();
      else if (kind == "bits") bits();
      else if (kind == "waiting") waiting();
      else system();
    }
    // Around again until the time is over.
    add([&](Assembler &a) { a.imm(MOVEA, 0, 0, 0); });
    const uint32_t here = p_.start + static_cast<uint32_t>(p_.flat().size()) * 2;
    const int32_t back = static_cast<int32_t>(p_.start - here);
    p_.code.push_back({static_cast<uint16_t>(JR << 10 | (back >> 16 & 0x3FF)), static_cast<uint16_t>(back)});
  }

private:
  Program &p_;
  Random &random_;

  template <typename F> void add(F &&f) {
    Assembler a(0);
    f(a);
    p_.code.push_back(a.code);
  }
  uint32_t any() { return random_.below(32); }
  uint32_t target() { // seldom a pointer
    const uint32_t r = random_.below(32);
    return r >= 8 && r < 16 && random_.chance(85) ? r + 8 : r;
  }
  uint32_t pointer() { return 8 + random_.below(8); }
  uint32_t place() {
    const uint32_t kind = random_.below(10), offset = random_.below(0x10000);
    if (p_.kind == "changing" && kind < 5) return p_.start + random_.below(600);
    if (kind == 9 && random_.chance(30)) { // where a window ends
      const auto &window = kWindows[random_.below(2)];
      return window[0] + (random_.chance(60) ? window[1] : 0) + random_.below(16) - 12;
    }
    return (kind < 4 ? kRam : kind < 6 ? kCart : kind < 8 ? kRom : random_.below(5) << 24) + offset + (random_.next() & 0xF8000000);
  }

  /** Writes over an instruction that comes right after, most likely in the same block. */
  void replaceAhead() {
    static constexpr Op kShort[] = {MOV, ADD, SUB, XOR, MOV_I, ADD_I, SETF, SHL_I};
    const uint32_t between = random_.below(4);
    const uint32_t place = p_.start + static_cast<uint32_t>(p_.flat().size()) * 2 + 12 + between * 2;
    const auto low = static_cast<int16_t>(place);
    Assembler other(0);
    other.op(kShort[random_.below(std::size(kShort))], any(), 16 + random_.below(12));
    add([&](Assembler &a) { a.imm(MOVEA, other.code[0], 0, 17); });
    add([&](Assembler &a) { a.imm(MOVHI, (place - low) >> 16, 0, 18); });
    add([&](Assembler &a) { a.store(ST_H, 17, low, 18); });
    for (uint32_t i = 0; i <= between; ++i) add([&](Assembler &a) { a.op(kShort[random_.below(std::size(kShort))], any(), 19 + random_.below(9)); });
  }
  /** The instruction a jump leads to is another one every time. */
  void replaceAndJump() {
    const uint32_t place = p_.start + static_cast<uint32_t>(p_.flat().size()) * 2 + 24;
    const auto low = static_cast<int16_t>(place);
    add([&](Assembler &a) { a.imm(MOVHI, (place - low) >> 16, 0, 18); });
    add([&](Assembler &a) { a.imm(MOVEA, low, 18, 18); });
    add([&](Assembler &a) { a.op(ADD_I, 1, 6); });
    add([&](Assembler &a) { a.imm(ANDI, 15, 6, 17); });
    add([&](Assembler &a) { a.imm(ORI, MOV_I << 10 | 19 << 5, 17, 17); });
    add([&](Assembler &a) { a.store(ST_H, 17, 0, 18); });
    add([&](Assembler &a) { a.op(JMP, 18); });
    add([&](Assembler &a) { a.op(MOV_I, 0, 19); });
  }
  void alu() {
    if (random_.chance(2)) { // the quotient that does not fit
      const uint32_t r = 16 + random_.below(14);
      add([&](Assembler &a) { a.imm(MOVHI, 0x8000, 0, r); });
      add([&](Assembler &a) { a.op(MOV_I, static_cast<uint32_t>(-1), 7); });
      add([&](Assembler &a) { a.op(random_.chance(80) ? DIV : DIVU, 7, r); });
      return;
    }
    static constexpr Op kPlain[] = {MOV, ADD, SUB, CMP, SHL, SHR, SAR, MUL, DIV, MULU, DIVU, OR, AND, XOR, NOT, MOV_I, ADD_I, SETF, CMP_I, SHL_I, SHR_I, SAR_I};
    static constexpr Op kWide[] = {MOVEA, ADDI, ORI, ANDI, XORI, MOVHI};
    if (random_.chance(70)) add([&](Assembler &a) { a.op(kPlain[random_.below(std::size(kPlain))], any(), target()); });
    else add([&](Assembler &a) { a.imm(kWide[random_.below(std::size(kWide))], anyNumber(random_), any(), target()); });
  }
  void memory() {
    static constexpr Op kLoads[] = {LD_B, LD_H, LD_W, LD_W, IN_B, IN_H, IN_W}, kStores[] = {ST_B, ST_H, ST_W, ST_W, OUT_B, OUT_H, OUT_W};
    const auto offset = static_cast<int16_t>(random_.chance(70) ? random_.below(64) : random_.next());
    if (random_.chance(50)) add([&](Assembler &a) { a.load(kLoads[random_.below(std::size(kLoads))], offset, pointer(), target()); });
    else if (random_.chance(95)) add([&](Assembler &a) { a.store(kStores[random_.below(std::size(kStores))], any(), offset, pointer()); });
    else add([&](Assembler &a) { a.load(CAXI, offset, pointer(), target()); });
  }
  void branches() {
    const uint32_t kind = random_.below(10);
    if (kind < 5) { // over a few instructions, after a comparison or not
      if (random_.chance(60)) add([&](Assembler &a) { a.op(random_.chance(50) ? CMP : CMP_I, any(), any()); });
      const size_t at = p_.code.size();
      p_.code.push_back({});
      const uint32_t over = 1 + random_.below(4);
      for (uint32_t i = 0; i < over; ++i) alu();
      size_t bytes = 2;
      for (size_t i = at + 1; i < p_.code.size(); ++i) bytes += p_.code[i].size() * 2;
      p_.code[at] = {static_cast<uint16_t>(0x8000 | random_.below(16) << 9 | bytes)};
    } else if (kind < 8) { // a small loop
      const uint32_t counter = 3 + random_.below(5);
      add([&](Assembler &a) { a.op(MOV_I, 1 + random_.below(12), counter); });
      const size_t from = p_.code.size();
      const uint32_t inside = 1 + random_.below(5);
      for (uint32_t i = 0; i < inside; ++i) random_.chance(60) ? alu() : memory();
      add([&](Assembler &a) { a.op(ADD_I, static_cast<uint32_t>(-1), counter); });
      size_t bytes = 0;
      for (size_t i = from; i < p_.code.size(); ++i) bytes += p_.code[i].size() * 2;
      p_.code.push_back({static_cast<uint16_t>(0x8000 | (random_.chance(80) ? BNE : BGT) << 9 | (-static_cast<int>(bytes) & 0x1FE))});
    } else { // a call there and back: JAL over JMP to it
      add([&](Assembler &a) { a.half(JAL << 10); a.half(6); });
      add([&](Assembler &a) { a.half(0x8000 | BR << 9 | 8); });
      alu();
      if (p_.code.back().size() == 1) add([&](Assembler &a) { a.nop(); });
      add([&](Assembler &a) { a.op(JMP, 31); });
    }
  }
  /** Loops that wait for an interrupt, which adds to r2, and such as only look like it: they count, write, read a chip. */
  void waiting() {
    static constexpr Op kPlain[] = {MOV, CMP, ADD, AND, OR, NOT, MOV_I, CMP_I, ADD_I, SHL_I};
    static constexpr Op kWide[] = {MOVEA, ADDI, ANDI, MOVHI};
    static constexpr Op kLoads[] = {LD_B, LD_H, LD_W, IN_H};
    const auto some = [&] { return random_.chance(25) ? 2 : random_.chance(15) ? 0 : 19 + random_.below(5); };
    if (random_.chance(40)) add([&](Assembler &a) { a.op(ADD_I, 1, 2); });
    const size_t from = p_.code.size();
    const bool carried = random_.chance(15); // goes on or not by the carry of the round before
    if (carried) {
      static constexpr Op kLogic[] = {AND, OR, XOR, NOT};
      add([&](Assembler &a) { a.op(MOV, 21 + random_.below(3), 19); });
      add([&](Assembler &a) { a.op(kLogic[random_.below(4)], some(), 19); });
      add([&](Assembler &a) { a.op(SETF, 1 + random_.below(2) * 8, 20); });
      add([&](Assembler &a) { a.op(CMP_I, 1, 20); });
    }
    const uint32_t inside = carried ? 0 : 1 + random_.below(5);
    for (uint32_t i = 0; i < inside; ++i) {
      const uint32_t what = random_.below(20), to = 19 + random_.below(5);
      if (what < 8) add([&](Assembler &a) { a.load(kLoads[random_.below(4)], random_.below(64), random_.chance(90) ? pointer() : to, to); });
      else if (what < 9) add([&](Assembler &a) { a.store(random_.chance(50) ? ST_H : ST_B, some(), random_.below(64), pointer()); });
      else if (what < 11) add([&](Assembler &a) { a.imm(MOVHI, random_.chance(70) ? 0x0500 : 0x0200, 0, to); });
      else if (what < 13) add([&](Assembler &a) { a.imm(kWide[random_.below(4)], random_.below(256), some(), to); });
      else if (what < 14) add([&](Assembler &a) { a.op(SETF, random_.below(16), to); });
      else add([&](Assembler &a) { a.op(kPlain[random_.below(std::size(kPlain))], some(), to); });
    }
    if (!carried && random_.chance(80)) add([&](Assembler &a) { a.op(random_.chance(50) ? CMP : CMP_I, some(), some()); });
    size_t bytes = 0;
    for (size_t i = from; i < p_.code.size(); ++i) bytes += p_.code[i].size() * 2;
    p_.code.push_back({static_cast<uint16_t>(0x8000 | random_.below(16) << 9 | (-static_cast<int>(bytes) & 0x1FE))});
  }
  void floats() {
    if (random_.chance(20)) {
      const uint32_t value = anyFloat(random_), r = 16 + random_.below(14);
      add([&](Assembler &a) { a.imm(MOVHI, value >> 16, 0, r); });
      add([&](Assembler &a) { a.imm(ORI, value, r, r); });
    }
    static constexpr uint32_t kSub[] = {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 4, 5, 6, 7};
    add([&](Assembler &a) { a.fpu(static_cast<Fpu>(random_.chance(98) ? kSub[random_.below(std::size(kSub))] : random_.below(64)), any(), target()); });
    if (random_.chance(15)) add([&](Assembler &a) { a.op(random_.chance(50) ? STSR : SETF, PSW, 16 + random_.below(12)); });
  }
  void bits() {
    const uint32_t from = place(), to = random_.chance(80) ? (random_.chance(50) ? kRam : kCart) + random_.below(0x10000) : place();
    if (random_.chance(85)) {
      add([&](Assembler &a) { a.imm(MOVEA, random_.below(64), 0, 26); });
      add([&](Assembler &a) { a.imm(MOVEA, random_.below(64), 0, 27); });
      add([&](Assembler &a) { a.imm(MOVEA, random_.chance(80) ? random_.below(300) : random_.below(3000), 0, 28); });
      add([&](Assembler &a) { a.imm(MOVHI, to >> 16, 0, 29); });
      add([&](Assembler &a) { a.imm(MOVEA, to & 0x7FFF, 29, 29); });
      add([&](Assembler &a) { a.imm(MOVHI, from >> 16, 0, 30); });
      add([&](Assembler &a) { a.imm(MOVEA, from & 0x7FFF, 30, 30); });
    } else {
      add([&](Assembler &a) { a.imm(ANDI, 0xFFF, 28, 28); });
    }
    static constexpr uint32_t kSub[] = {0, 1, 2, 3, 8, 9, 10, 11, 12, 13, 14, 15};
    add([&](Assembler &a) { a.op(BSTR, random_.chance(98) ? kSub[random_.below(std::size(kSub))] : any()); });
  }
  void system() {
    const uint32_t kind = random_.below(12);
    if (kind == 0) add([&](Assembler &a) { a.op(EI, 0); });
    else if (kind == 1) add([&](Assembler &a) { a.op(DI, 0); });
    else if (kind == 2) add([&](Assembler &a) { a.op(HALT, 0); });
    else if (kind == 3) add([&](Assembler &a) { a.op(TRAP, any()); });
    else if (kind < 7) add([&](Assembler &a) { a.op(STSR, random_.chance(80) ? random_.below(8) : any(), target()); });
    else if (kind == 7) { // flags and interrupt level
      add([&](Assembler &a) { a.imm(MOVEA, (random_.next() & 0x3F) | (random_.chance(20) ? 0x1000 : 0), 0, 17); });
      add([&](Assembler &a) { a.imm(MOVHI, random_.below(12), 17, 17); });
      add([&](Assembler &a) { a.op(LDSR, PSW, 17); });
    } else if (kind == 8) { // the instruction cache: clear, dump, restore
      const uint32_t what = random_.below(4);
      add([&](Assembler &a) { a.imm(MOVHI, kRam >> 16, 0, 17); });
      add([&](Assembler &a) { a.imm(ORI, 0x4000 | (what == 0 ? 0x01 : what == 1 ? 0x10 : what == 2 ? 0x20 : 0x02), 17, 17); });
      add([&](Assembler &a) { a.op(LDSR, CHCW, 17); });
    } else if (kind == 9) add([&](Assembler &a) { a.op(LDSR, random_.chance(70) ? 24 + random_.below(2) : random_.below(5), any()); });
    else if (kind == 10) add([&](Assembler &a) { a.half(random_.next()); });
    else { // "return" to a little further on
      add([&](Assembler &a) { a.op(MOV_I, 0, 17); });
      const auto to = p_.start + static_cast<uint32_t>(p_.flat().size()) * 2 + 16;
      add([&](Assembler &a) { a.imm(MOVHI, (to + 0x8000) >> 16, 0, 17); });
      add([&](Assembler &a) { a.imm(MOVEA, to, 17, 17); });
      add([&](Assembler &a) { a.op(LDSR, EIPC, 17); });
      add([&](Assembler &a) { a.op(LDSR, EIPSW, 0); });
      add([&](Assembler &a) { a.op(RETI, 0); });
    }
  }
};

Program makeProgram(const std::string &kind, uint64_t seed) {
  Program p;
  p.seed = seed;
  p.kind = kind;
  Random random(seed);
  p.start = kind == "changing" || random.chance(20) ? kRam + 0x100 * random.below(200) : random.chance(5) ? (random.chance(70) ? kRom : kRam) + 0xFF80 : kRom + 0x40 * random.below(400);
  const bool atEnd = (p.start & 0xFFFF) == 0xFF80;
  Writer(p, random).write(atEnd ? 12 : 4 + random.below(random.chance(30) ? 220 : 60));
  if (atEnd && random.chance(60)) { // over the end of the memory
    p.code.pop_back();
    for (size_t size = p.flat().size() * 2; size < 0x80; size += 2) p.code.push_back({static_cast<uint16_t>(0x8000 | NOP << 9)});
  }
  p.length = 200 + random.below(6000);
  for (int64_t time = random.below(400); random.chance(80) && p.events.size() < kTimes; time += 1 + random.below(900))
    p.events.push_back({time, random.chance(40) ? -1 : static_cast<int>(random.below(6))});
  return p;
}

const char *nameOf(uint16_t op) {
  static constexpr const char *kNames[] = {
      "mov", "add", "sub", "cmp", "shl", "shr", "jmp", "sar", "mul", "div", "mulu", "divu", "or", "and", "xor", "not",
      "mov i", "add i", "setf", "cmp i", "shl i", "shr i", "ei", "sar i", "trap", "reti", "halt", "?", "ldsr", "stsr", "di", "bstr",
      "b", "b", "b", "b", "b", "b", "b", "b", "movea", "addi", "jr", "jal", "ori", "andi", "xori", "movhi",
      "ld.b", "ld.h", "?", "ld.w", "st.b", "st.h", "?", "st.w", "in.b", "in.h", "caxi", "in.w", "out.b", "out.h", "fpu", "out.w"};
  return kNames[op >> 10];
}
void print(const Program &p) {
  uint32_t at = p.start;
  for (const auto &c : p.code) {
    if (c[0] == (0x8000 | NOP << 9)) {
      at += static_cast<uint32_t>(c.size()) * 2;
      continue;
    }
    printf("    %08X ", at);
    for (int i = 0; i < 2; ++i) i < static_cast<int>(c.size()) ? printf(" %04X", c[i]) : printf("     ");
    printf("  %s %u, %u\n", nameOf(c[0]), c[0] & 31, c[0] >> 5 & 31);
    at += static_cast<uint32_t>(c.size()) * 2;
  }
}
} // namespace

int comparePrograms(MakeCpu reference, MakeCpu tested, const ProgramOptions &options) {
  int differences = 0;
  for (const char *kind : kKinds) {
    if (!options.only.empty() && options.only != kind) continue;
    int bad = 0;
    int64_t clocks = 0;
    for (uint32_t i = 0; i < options.count; ++i) {
      Program p = makeProgram(kind, options.seed + i);
      const auto check = [&](const Program &q, uint64_t cuts) { return difference(run(q, reference, 0, nullptr), run(q, tested, cuts, reference)); };
      const uint64_t cuts = reference == tested || i % 3 ? options.seed + i + 1 : 0;
      std::string found = check(p, cuts);
      clocks += p.length;
      if (found.empty()) continue;
      if (++bad > static_cast<int>(options.examples)) continue;
      // Only what matters: everything else becomes "nothing" of the same length.
      for (auto &c : p.code) {
        const auto kept = c;
        for (auto &half : c) half = 0x8000 | NOP << 9;
        const std::string still = check(p, cuts);
        if (still.empty()) c = kept;
        else found = still;
      }
      printf("  DIFFERS %s seed=%llu: %s\n", kind, (unsigned long long)p.seed, found.c_str());
      print(p);
    }
    printf("%-9s %u programs, %lld million clocks, %d differ\n", kind, options.count, (long long)(clocks / 1000000), bad);
    differences += bad;
  }
  return differences;
}

uint64_t fpuHash() {
  Hash hash;
  Random random(9);
  const auto each = [&](float32 a, float32 b) {
    float32 (*const operations[])(float32, float32) = {float32_add, float32_sub, float32_mul, float32_div};
    for (const auto operation : operations) {
      float_exception_flags = 0;
      if (operation == float32_div && !(b & 0x7FFFFFFF)) continue; // the processor refuses it before
      hash.add(operation(a, b));
      hash.add(static_cast<uint64_t>(float_exception_flags));
    }
    hash.add(float32_eq(a, b) | float32_lt(a, b) << 1);
    float_exception_flags = 0;
    hash.add(static_cast<uint32_t>(float32_to_int32(a)));
    hash.add(static_cast<uint32_t>(float32_to_int32_round_to_zero(a)));
    hash.add(int32_to_float32(static_cast<int32_t>(a ^ b)));
    hash.add(static_cast<uint64_t>(float_exception_flags));
  };
  const auto usual = [](float32 f) { const uint32_t e = f >> 23 & 0xFF; return e != 0xFF && (e || !(f & 0x7FFFFF)); };
  for (const uint32_t a : kFloats)
    for (const uint32_t b : kFloats)
      if (usual(a) && usual(b)) each(a, b);
  for (int i = 0; i < 2000000; ++i) {
    const uint32_t a = anyFloat(random), b = i % 5 ? anyFloat(random) : (a ^ (random.next() & 0x80000003));
    if (usual(a) && usual(b)) each(a, b);
  }
  return hash.value;
}
