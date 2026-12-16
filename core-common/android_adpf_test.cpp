// SPDX-License-Identifier: GPL-3.0-or-later
// Host or on-device check of the shared ADPF helper. On Android it also opens a
// real hint session for this thread when the system supports one.
#include "android_adpf.h"
#include <cstdio>
#include <limits>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #condition); return 1; } } while (0)
using namespace emucored::adpf;
int main() {
  // Targets: guest refresh times emulation speed, clamped; 0 means unthrottled.
  CHECK(TargetFrameNs(60.0, 1.0) == 16'666'666);
  CHECK(TargetFrameNs(59.94, 1.0) == 16'683'350);
  CHECK(TargetFrameNs(0.0, 1.0) == 16'666'666);  // unknown refresh falls back to 60 Hz
  CHECK(TargetFrameNs(60.0, 4.0) == 4'166'666);
  CHECK(TargetFrameNs(60.0, 8.0) == kMinTargetNs);
  CHECK(TargetFrameNs(60.0, 0.25) == kMaxTargetNs);
  CHECK(TargetFrameNs(60.0, 0.0) == 0);
  CHECK(TargetFrameNs(60.0, -1.0) == 0);
  CHECK(TargetFrameNs(60.0, std::numeric_limits<double>::quiet_NaN()) == 0);

  // Thread lists: positive, sorted, unique (single-core Dolphin repeats the CPU tid).
  const int32_t tids[] = {42, 0, 7, 42, -3};
  const auto normalized = NormalizeThreads(tids, 5);
  CHECK(normalized.size() == 2 && normalized[0] == 7 && normalized[1] == 42);
  CHECK(NormalizeThreads(nullptr, 3).empty());

  // Frame intervals: the first sample and pause-sized gaps are not frames.
  FrameIntervalTracker tracker;
  CHECK(tracker.Sample(1'000'000'000) == 0);
  CHECK(tracker.Sample(1'016'000'000) == 16'000'000);
  CHECK(tracker.Sample(1'016'000'000) == 0);
  CHECK(tracker.Sample(3'000'000'000) == 0);
  CHECK(tracker.Sample(3'020'000'000) == 20'000'000);
  tracker.Reset();
  CHECK(tracker.Sample(3'040'000'000) == 0);

  // Session lifecycle never throws, with or without system support.
  CHECK(MonotonicNs() > 0);
  {
    LoopThreadHint hint;
    const int64_t start = MonotonicNs();
    for (int frame = 0; frame < 4; ++frame) hint.Frame(start + frame * 16'666'666LL, 16'666'666);
    const bool opened = HasSession();
    std::printf("hint session on this system: %s\n", opened ? "created" : "unavailable");
    hint.Pause();
    CHECK(!HasSession());
    hint.Frame(MonotonicNs(), 16'666'666);
    CHECK(HasSession() == opened);
    hint.Frame(MonotonicNs(), 0);  // unthrottled closes it
    CHECK(!HasSession());
  }
  CHECK(!HasSession());
  Shutdown();
  std::puts("PASS android adpf: targets, threads, intervals, session lifecycle");
}
