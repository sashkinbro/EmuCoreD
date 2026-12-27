// SPDX-License-Identifier: GPL-3.0-or-later
#include "watched.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "assembler.h"
#include "cpu/recompiler.h"

uint64_t seenAtEvents = 0;

namespace {
template <typename Base> struct Watched : Base {
  using Base::Base;
  static inline vb::Cpu::EventHandler real = nullptr;
  static inline Watched *me = nullptr;
  static void add(uint32_t value) {
    seenAtEvents = (seenAtEvents ^ value) * 0x100000001B3ull;
    seenAtEvents ^= seenAtEvents >> 29;
  }
  static v810_timestamp_t event(v810_timestamp_t clock) {
    add(static_cast<uint32_t>(clock));
    add(me->pc());
    for (int i = 1; i < 32; ++i) add(me->registers()[i]); // whatever is in r0 is never read
    for (int i = 0; i < 32; ++i) add(me->systemRegisters()[i]);
    return real(clock);
  }
  void run(vb::Cpu::EventHandler events) override {
    real = events;
    me = this;
    Base::run(event);
  }
};
} // namespace

namespace {
Recompiler *counting = nullptr;
}
std::unique_ptr<vb::Cpu> makeCounting(const vb::CpuBus &bus) {
  Recompiler::Counting = true;
  auto made = std::make_unique<Recompiler>(bus);
  Recompiler::Counting = false;
  counting = made.get();
  return made;
}
Work workDone() {
  const Recompiler::Work w = counting->work();
  return {w.guest, w.host, w.interpreted, w.blocks};
}

static std::string inWords(uint32_t pc, uint16_t half, uint16_t second) {
  static constexpr const char *kNames[64] = {
      "mov", "add", "sub", "cmp", "shl", "shr", "jmp", "sar", "mul", "div", "mulu", "divu", "or", "and", "xor", "not",
      "mov", "add", "setf", "cmp", "shl", "shr", "ei", "sar", "trap", "reti", "halt", "?", "ldsr", "stsr", "di", "bstr",
      "", "", "", "", "", "", "", "", "movea", "addi", "jr", "jal", "ori", "andi", "xori", "movhi",
      "ld.b", "ld.h", "?", "ld.w", "st.b", "st.h", "?", "st.w", "in.b", "in.h", "caxi", "in.w", "out.b", "out.h", "fpp", "out.w"};
  static constexpr const char *kBranches[16] = {"bv", "bl", "be", "bnh", "bn", "br", "blt", "ble", "bnv", "bnl", "bne", "bh", "bp", "nop", "bge", "bgt"};
  char text[64];
  const unsigned op = half >> 10, from = half & 31, to = half >> 5 & 31;
  const int value = from >= 16 ? static_cast<int>(from) - 32 : static_cast<int>(from), offset = static_cast<int16_t>(second);
  if (half >> 13 == 4) snprintf(text, sizeof(text), "%s %07X", kBranches[half >> 9 & 15], pc + (static_cast<int32_t>(half << 23) >> 23 & ~1));
  else if (op >= 0x30 && op != 0x3E) snprintf(text, sizeof(text), "%s r%u, %d[r%u]", kNames[op], to, offset, from);
  else if (op == 0x2A || op == 0x2B) snprintf(text, sizeof(text), "%s %07X", kNames[op], pc + ((half & 0x3FF) << 16 | second));
  else if (op == 0x3E) snprintf(text, sizeof(text), "fpp %u r%u, r%u", second >> 10, from, to);
  else if (op >= 0x28) snprintf(text, sizeof(text), "%s %d, r%u, r%u", kNames[op], offset, from, to);
  else if (op >= 0x10) snprintf(text, sizeof(text), "%s %d, r%u", kNames[op], value, to);
  else snprintf(text, sizeof(text), "%s r%u, r%u", kNames[op], from, to);
  return text;
}
void showHottest(size_t most, const std::vector<uint8_t> &rom) {
  static std::vector<uint64_t> before;
  auto paths = counting->paths();
  if (before.empty()) {
    for (const auto &p : paths) before.push_back(p.count);
    return;
  }
  double all = 0;
  for (size_t i = 0; i < paths.size(); ++i) {
    if (i < before.size() && before[i] <= paths[i].count) paths[i].count -= before[i];
    all += static_cast<double>(paths[i].count * paths[i].host);
  }
  std::sort(paths.begin(), paths.end(), [](const auto &a, const auto &b) { return a.count * a.host > b.count * b.host; });
  for (size_t i = 0; i < std::min(most, paths.size()); ++i) {
    const auto &p = paths[i];
    printf("  %4.1f%% %07X %u instructions, %u of the host:", static_cast<double>(p.count * p.host) / all * 100, p.pc, p.guest, p.host);
    for (uint32_t n = 0, pc = p.pc; n < p.guest && (pc >> 24 & 7) == 7; ++n) {
      const auto half = [&](uint32_t at) { return static_cast<uint16_t>(rom[at % rom.size()] | rom[(at + 1) % rom.size()] << 8); };
      printf("%s %s", n ? ";" : "", inWords(pc, half(pc), half(pc + 2)).c_str());
      pc += half(pc) >> 13 != 4 && half(pc) >> 10 >= 0x28 ? 4 : 2;
    }
    puts("");
  }
  before.clear();
}

std::unique_ptr<vb::Cpu> makeWatchedInterpreter(const vb::CpuBus &bus) { return std::make_unique<Watched<V810>>(bus); }
std::unique_ptr<vb::Cpu> makeWatchedRecompiler(const vb::CpuBus &bus) { return std::make_unique<Watched<Recompiler>>(bus); }

int checkReplacedCode() {
  static std::vector<uint8_t> ram(65536 + 1024);
  vb::CpuBus bus;
  bus.region[5] = {ram.data(), 0xFFFF, true};
  const auto cpu = makeCounting(bus);
  cpu->reset();
  cpu->setPc(0x05000100);
  static vb::Cpu *running;
  running = cpu.get();
  // A loop that adds `step` to r1; returns how much of the frame was interpreted.
  const auto frame = [&](int step) {
    v810::Assembler a(0);
    a.imm(v810::MOVEA, step, 0, 2);
    a.op(v810::ADD, 2, 1);
    a.half(0x8000 | v810::BR << 9 | (-6 & 0x1FE));
    if (std::memcmp(&ram[0x100], a.code.data(), a.code.size() * 2)) {
      std::memcpy(&ram[0x100], a.code.data(), a.code.size() * 2);
      cpu->invalidate(0x05000100, 8);
    }
    const Work before = workDone();
    cpu->clock = 0;
    cpu->nextEvent = 10000;
    cpu->run([](v810_timestamp_t clock) -> v810_timestamp_t {
      if (clock >= 10000) running->stop();
      return 10000;
    });
    const Work after = workDone();
    const double interpreted = after.interpreted - before.interpreted;
    return interpreted / (interpreted + after.guest - before.guest);
  };
  double replaced = 0, quiet = 1;
  for (int i = 0; i < 200; ++i) replaced = std::max(replaced, frame(i + 1));
  for (int i = 0; i < 200; ++i) quiet = frame(200);
  // 5 clocks around, 10000 a frame.
  const uint32_t expected = (200 * 201 / 2 + 200 * 200) * 2000u, got = cpu->registers()[1];
  const bool ok = replaced > 0.95 && quiet < 0.05 && got / 2000 >= expected / 2000 - 1000 && got / 2000 <= expected / 2000 + 1000;
  printf("replaced code: %.0f%% interpreted while it changes, %.0f%% after; sum %u, about %u: %s\n", replaced * 100, quiet * 100, got, expected, ok ? "ok" : "FAIL");
  return !ok;
}
