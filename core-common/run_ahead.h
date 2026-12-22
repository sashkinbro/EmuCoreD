// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

/// Shows a frame from the near future: the game runs a few frames more with the buttons as they are,
/// the last of them is drawn, and then the game returns to where it was. A press shows that much earlier.
class RunAhead {
public:
  /// `run_ahead_frames` is OFF or 1..4. False for any other option or value.
  bool setOption(const std::string &key, const std::string &value) {
    if (key != "run_ahead_frames") return false;
    if (value == "OFF") frames_ = 0;
    else if (value.size() == 1 && value[0] >= '1' && value[0] <= '4') frames_ = value[0] - '0';
    else return false;
    return true;
  }
  /// How many frames to look ahead; none while fast-forwarding or going back.
  int frames(double speed, bool goingBack) const { return goingBack || speed > 1 ? 0 : frames_; }

private:
  int frames_ = 0;
};
