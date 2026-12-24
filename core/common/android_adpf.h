// SPDX-License-Identifier: GPL-3.0-or-later
// Android Dynamic Performance Framework (APerformanceHint) session shared by the
// natively threaded cores. Ported from EmuCoreX's runtime/android_adpf.cpp.
//
// Without input, Android's touch boost ends and some governors (MediaTek in
// particular) lower CPU clocks until an emulator misses its frame budget. A hint
// session tells the scheduler which threads run the emulated frame and how long
// each frame took against its target, so clocks follow the actual workload.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace emucored::adpf {

constexpr int64_t kMinTargetNs = 4'000'000;    // 250 Hz
constexpr int64_t kMaxTargetNs = 50'000'000;   // 20 Hz
constexpr int64_t kMinActualNs = 1'000'000;    // 1 ms
constexpr int64_t kMaxActualNs = 100'000'000;  // 100 ms
// A gap this long is a pause, surface loss or boot stall, not a frame.
constexpr int64_t kMaxFrameGapNs = 1'000'000'000;

/** Target frame time for a guest refresh rate and emulation speed; 0 when unthrottled. */
inline int64_t TargetFrameNs(double refresh_hz, double speed) {
  if (!(speed > 0.0) || !(speed < 100.0)) return 0;
  const double hz = (refresh_hz > 1.0 && refresh_hz < 1000.0) ? refresh_hz : 60.0;
  const auto ns = static_cast<int64_t>(1'000'000'000.0 / (hz * speed));
  return std::clamp<int64_t>(ns, kMinTargetNs, kMaxTargetNs);
}

/** Positive, sorted and unique thread ids; a single-core configuration repeats ids. */
inline std::vector<int32_t> NormalizeThreads(const int32_t* tids, size_t count) {
  std::vector<int32_t> result;
  if (!tids) return result;
  for (size_t i = 0; i < count; ++i)
    if (tids[i] > 0) result.push_back(tids[i]);
  std::sort(result.begin(), result.end());
  result.erase(std::unique(result.begin(), result.end()), result.end());
  return result;
}

/**
 * Wall-clock time between consecutive frame boundaries on one thread. Includes the
 * throttle sleep, like EmuCoreX: a frame that keeps up reports its target, a late
 * frame reports more, and the scheduler raises clocks before the guest slows down.
 */
class FrameIntervalTracker {
 public:
  /** Returns the interval that just ended, or 0 when there is no valid sample. */
  int64_t Sample(int64_t now_ns) {
    const int64_t previous = last_ns_;
    last_ns_ = now_ns;
    if (previous <= 0 || now_ns <= previous) return 0;
    const int64_t interval = now_ns - previous;
    return interval > kMaxFrameGapNs ? 0 : interval;
  }
  void Reset() { last_ns_ = 0; }

 private:
  int64_t last_ns_ = 0;
};

/** CLOCK_MONOTONIC nanoseconds, the clock the frame intervals are measured on. */
int64_t MonotonicNs();

// Session control. All calls are no-ops when the API is unavailable (the NDK
// API needs Android 13 / API 33, and some vendor builds lack hint support) and
// never throw.
// One session per process: a single core runs at a time.
void UpdateSessionThreads(const int32_t* tids, size_t count, int64_t target_ns);
/** Non-blocking; drops the sample if the session is being changed concurrently. */
void ReportActualDuration(int64_t actual_ns);
void Shutdown();
bool HasSession();

/**
 * Lives on the stack of a thread that does a part of every frame (a software
 * renderer, a Vulkan submit or present thread): the loop's session covers it
 * from the next frame on, so the scheduler does not park it on a small core.
 */
class HelperThread {
 public:
  HelperThread();
  ~HelperThread();
  HelperThread(const HelperThread&) = delete;
  HelperThread& operator=(const HelperThread&) = delete;

 private:
  int32_t tid_;
};

/**
 * Hint session for a core whose frame is paced by one loop thread (DS, 3DS).
 * Not thread-safe: every call must come from that loop thread.
 */
class LoopThreadHint {
 public:
  LoopThreadHint() = default;
  LoopThreadHint(const LoopThreadHint&) = delete;
  LoopThreadHint& operator=(const LoopThreadHint&) = delete;
  ~LoopThreadHint() { Pause(); }

  /**
   * Call once per emulated frame. Opens the session for the calling thread on
   * the first frame, follows target changes and reports the frame interval.
   * A target of 0 (unthrottled) closes the session.
   * [work_ns] is what the frame took without the limiter's sleep, when the core knows it:
   * reported instead of the interval, it lets the clocks drop while the game keeps up.
   */
  void Frame(int64_t now_ns, int64_t target_ns, int64_t work_ns = 0);
  /** Closes the session while the guest is paused or stopping. */
  void Pause();

 private:
  FrameIntervalTracker tracker_;
  bool requested_ = false;
  int32_t tid_ = 0;
  int64_t target_ns_ = 0;
  uint32_t helpers_seen_ = 0;
};

}  // namespace emucored::adpf
