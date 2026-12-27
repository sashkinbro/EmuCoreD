// SPDX-License-Identifier: GPL-3.0-or-later
#include "watched.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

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
