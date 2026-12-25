// SPDX-License-Identifier: GPL-3.0-or-later
// Lets a console thread follow the display, so that every frame stays on the screen equally long. A timer
// of its own drifts against the refresh: for seconds the frames are ready just when the display takes the
// next one, and some are shown twice and others never. DisplayClock.kt does the same for the smaller cores.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#ifdef __ANDROID__
#include <android/choreographer.h>
#include <android/looper.h>
#include <mutex>
#include <pthread.h>
#include <thread>
#include <time.h>
#endif

namespace emucored {

/** One refresh of the display, and how long a refresh takes. 0 when it is not known. */
struct DisplayRefresh {
  int64_t time_ns = 0;
  double period_ns = 0;
};

/** How long a console frame lasts in whole refreshes, or 0 when the two rates are more than 1% apart. */
inline double DisplayFramePeriodNs(double refresh_ns, double guest_ns) {
  if (!(refresh_ns > 0) || !(guest_ns > 0)) return 0;
  const double refreshes = std::round(guest_ns / refresh_ns);
  if (refreshes < 1) return 0;
  const double period = refreshes * refresh_ns;
  return std::abs(guest_ns / period - 1) <= 0.01 ? period : 0;
}

/** How far a time is from the nearest refresh: negative before it, positive after it. */
inline double DisplayPhaseNs(int64_t time_ns, const DisplayRefresh& refresh) {
  return std::remainder(static_cast<double>(time_ns - refresh.time_ns), refresh.period_ns);
}

/** The refresh time over many refreshes, from two of them and a rough period; 0 when they do not agree. */
inline double RefinedRefreshNs(int64_t from_ns, int64_t to_ns, double rough_ns) {
  if (!(rough_ns > 0) || to_ns <= from_ns) return 0;
  const double span = static_cast<double>(to_ns - from_ns), count = std::round(span / rough_ns);
  if (count < 1) return 0;
  const double refined = span / count;
  return std::abs(refined / rough_ns - 1) < 0.002 ? refined : 0;
}

/** Where within a refresh the pictures come out: their running mean, as a direction. */
struct PresentPlace {
  double sine = 0, cosine = 0;

  void Note(int64_t time_ns, const DisplayRefresh& refresh) {
    const double angle = 2 * M_PI * DisplayPhaseNs(time_ns, refresh) / refresh.period_ns;
    sine += (std::sin(angle) - sine) / 16;
    cosine += (std::cos(angle) - cosine) / 16;
  }

  /** What to add to the length of a console frame, so that pictures move to <target>, a part of a refresh. */
  double CorrectionNs(double guest_ns, const DisplayRefresh& refresh, double target) const {
    const double period = DisplayFramePeriodNs(refresh.period_ns, guest_ns);
    if (period == 0) return 0;
    double off = 0;
    if (sine * sine + cosine * cosine > 0.05)  // else spread over the whole refresh: no place to speak of
      off = std::remainder(target - std::atan2(sine, cosine) / (2 * M_PI), 1.0) * refresh.period_ns;
    return period - guest_ns + std::clamp(off / 128, -60000.0, 60000.0);
  }
};

#ifdef __ANDROID__
/** Looks at a few refreshes twice a second, on a thread of its own. Start and Stop belong to one thread. */
class DisplayClock {
 public:
  DisplayClock() = default;
  DisplayClock(const DisplayClock&) = delete;
  DisplayClock& operator=(const DisplayClock&) = delete;
  ~DisplayClock() { Stop(); }

  void Start() {
    if (thread_.joinable()) return;
    stopping_ = false;
    base_ns_ = 0;
    thread_ = std::thread([this] { Run(); });
  }

  void Stop() {
    if (!thread_.joinable()) return;
    {
      std::lock_guard lock(mutex_);
      stopping_ = true;
      if (looper_) ALooper_wake(looper_);
    }
    thread_.join();
    refresh_ = {};
  }

  DisplayRefresh Refresh() {
    std::lock_guard lock(mutex_);
    return refresh_;
  }

 private:
  static constexpr int kSamples = 4;
  static constexpr long kLookEveryMs = 500;

  void Run() {
    pthread_setname_np(pthread_self(), "EmuCore-display");
    ALooper* looper = ALooper_prepare(0);
    choreographer_ = AChoreographer_getInstance();
    if (!choreographer_) return;
    {
      std::lock_guard lock(mutex_);
      looper_ = looper;
    }
    seen_ = 0;
    AChoreographer_postFrameCallback(choreographer_, OnFrame, this);
    while (true) {
      {
        std::lock_guard lock(mutex_);
        if (stopping_) break;
      }
      if (ALooper_pollOnce(-1, nullptr, nullptr, nullptr) == ALOOPER_POLL_ERROR) break;
    }
    // Callbacks that are still posted go with the looper of this thread.
    std::lock_guard lock(mutex_);
    looper_ = nullptr;
  }

  static void OnFrame(long time, void* data) { static_cast<DisplayClock*>(data)->Look(time); }

  void Look(int64_t time_ns) {
    if (seen_ == 0) shortest_ns_ = INT64_MAX;
    else shortest_ns_ = std::min(shortest_ns_, time_ns - previous_ns_);  // a late callback misses refreshes
    previous_ns_ = time_ns;
    if (++seen_ < kSamples) {
      AChoreographer_postFrameCallback(choreographer_, OnFrame, this);
      return;
    }
    const double rough = static_cast<double>(shortest_ns_);
    const double refined = base_ns_ > 0 ? RefinedRefreshNs(base_ns_, time_ns, rough) : 0;
    base_ns_ = time_ns;
    seen_ = 0;
    {
      std::lock_guard lock(mutex_);
      refresh_ = {time_ns, refined > 0 ? refined : rough};
    }
    AChoreographer_postFrameCallbackDelayed(choreographer_, OnFrame, this, kLookEveryMs);
  }

  std::mutex mutex_;  // refresh_, looper_ and stopping_
  DisplayRefresh refresh_;
  ALooper* looper_ = nullptr;
  bool stopping_ = false;
  std::thread thread_;
  // Only the thread of the clock uses these.
  AChoreographer* choreographer_ = nullptr;
  int seen_ = 0;
  int64_t previous_ns_ = 0, shortest_ns_ = 0, base_ns_ = 0;
};

/** For a console whose timer does not start frames one by one: tells how much longer or shorter they should be. */
class DisplayFollower {
 public:
  void Start() { clock_.Start(); }
  void Stop() {
    clock_.Stop();
    std::lock_guard lock(mutex_);
    place_ = {};
  }

  /** A picture was handed to the display. Any thread. */
  void Presented() {
    const DisplayRefresh refresh = clock_.Refresh();
    if (!(refresh.period_ns > 0)) return;
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);  // the clock of the choreographer
    std::lock_guard lock(mutex_);
    place_.Note(now.tv_sec * 1'000'000'000ll + now.tv_nsec, refresh);
  }

  /** Pictures come out soon after a refresh, which leaves most of it for the GPU. */
  double CorrectionNs(double guest_ns) {
    const DisplayRefresh refresh = clock_.Refresh();
    std::lock_guard lock(mutex_);
    return place_.CorrectionNs(guest_ns, refresh, 0.25);
  }

 private:
  DisplayClock clock_;
  std::mutex mutex_;
  PresentPlace place_;
};
#endif

}  // namespace emucored
