// SPDX-License-Identifier: GPL-3.0-or-later
// Tells the display how often the guest draws, so 60, 50 or 30 fps content gets an even
// cadence instead of beating against a 90 or 120 Hz panel.
#pragma once

#include <android/native_window.h>
#include <cmath>
#include <cstdint>
#include <dlfcn.h>

namespace emucored {

/** Android 11+; looked up at run time because the app supports Android 8. A rate of 0 clears the hint. */
inline void SetWindowFrameRate(ANativeWindow* window, double refresh_hz) {
  using SetFrameRate = int32_t (*)(ANativeWindow*, float, int8_t);
  static const auto set_frame_rate =
      reinterpret_cast<SetFrameRate>(dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate"));
  if (!window || !set_frame_rate) return;
  const bool valid = std::isfinite(refresh_hz) && refresh_hz >= 20.0 && refresh_hz <= 240.0;
  constexpr int8_t kFixedSource = 1;  // ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_FIXED_SOURCE
  set_frame_rate(window, valid ? static_cast<float>(refresh_hz) : 0.0f, valid ? kFixedSource : 0);
}

/** Remembers what a window was told, so it can be synced on every frame. */
struct WindowFrameRate {
  ANativeWindow* window = nullptr;
  double rate = -1;
  void sync(ANativeWindow* current, double refresh_hz) {
    if (!current || (current == window && refresh_hz == rate)) return;
    SetWindowFrameRate(current, refresh_hz);
    window = current;
    rate = refresh_hz;
  }
  /** A new window can get the address of a released one. */
  void forget() { window = nullptr; }
};

}  // namespace emucored
