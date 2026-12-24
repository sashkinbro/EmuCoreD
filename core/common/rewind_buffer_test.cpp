// SPDX-License-Identifier: GPL-3.0-or-later
#include "rewind_buffer.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
using State = std::vector<uint8_t>;
int main() {
  std::mt19937 random(7);
  // Every snapshot comes back exactly, also when its size changes, in any order of pushes and pops.
  for (int round = 0; round < 200; ++round) {
    RewindBuffer buffer(1u << 30);
    std::vector<State> expected;
    State state(random() % 700 + 1);
    for (int i = 0; i < 300; ++i) {
      if (random() % 3) {
        if (random() % 8 == 0) state.resize(random() % 700 + 1);
        for (int n = random() % 40; n > 0; --n) state[random() % state.size()] = uint8_t(random());
        buffer.push(state);
        expected.push_back(state);
      } else {
        State got;
        CHECK(buffer.pop(got) == !expected.empty());
        if (expected.empty()) continue;
        CHECK(got == expected.back());
        if (expected.size() > 1) expected.pop_back();
        state = got;
      }
      CHECK(buffer.count() == expected.size());
    }
  }
  // The budget drops the oldest snapshots only.
  RewindBuffer small(4096);
  State big(1024);
  for (int i = 0; i < 100; ++i) { for (auto &b : big) b = uint8_t(random()); small.push(big); CHECK(small.used() <= 4096); }
  State got;
  CHECK(small.pop(got) && got == big && small.count() == 3);
  // The switch, the held button and twice the speed.
  Rewinder rewinder(4);
  int saved = 0;
  auto save = [&] { return State(8, uint8_t(++saved)); };
  for (int i = 0; i < 40; ++i) rewinder.capture(save);
  CHECK(saved == 0);
  CHECK(!rewinder.setOption("volume", "1") && rewinder.setOption("rewinding", "true") && !rewinder.active());
  CHECK(rewinder.setOption("rewind", "true"));
  for (int i = 0; i < 40; ++i) rewinder.capture(save);
  CHECK(saved == 10);
  CHECK(rewinder.setOption("rewinding", "true") && rewinder.active());
  int shown = 0;
  for (int i = 0; i < 20; ++i) if (rewinder.step(got)) CHECK(got[0] == 10 - shown++);
  CHECK(shown == 10);
  for (int i = 0; i < 4; ++i) if (rewinder.step(got)) CHECK(got[0] == 1); // waits at the oldest
  rewinder.setOption("rewind", "false");
  CHECK(!rewinder.active());
  // What it costs for a state as large as a GBA's.
  RewindBuffer timed;
  State gba(400 * 1024);
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; ++i) { for (int n = 0; n < 2000; ++n) gba[random() % gba.size()] = uint8_t(random()); timed.push(gba); }
  const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / 1000;
  std::printf("ok, %.0f us per snapshot, %zu snapshots in %zu MB\n", us, timed.count(), timed.used() >> 20);
}
