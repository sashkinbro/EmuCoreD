// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

/// Snapshots of a running game, the newest one whole and every older one as its difference from the
/// next: two neighbouring states are nearly equal. The oldest are dropped once the budget is used up.
class RewindBuffer {
public:
  explicit RewindBuffer(size_t budget = 32u << 20) : budget_(budget) {}

  void push(const std::vector<uint8_t> &state) {
    if (state.empty()) return;
    if (!newest_.empty()) {
      older_.push_back({newest_.size(), difference(newest_, state)});
      used_ += older_.back().words.size() * sizeof(uint64_t);
    }
    newest_ = state;
    while (used_ > budget_ && !older_.empty()) {
      used_ -= older_.front().words.size() * sizeof(uint64_t);
      older_.pop_front();
    }
  }

  /// Takes the newest snapshot. The oldest one stays, so the game waits there. False if there is none.
  bool pop(std::vector<uint8_t> &state) {
    if (newest_.empty()) return false;
    state = newest_;
    if (older_.empty()) return true;
    const Step step = std::move(older_.back());
    older_.pop_back();
    used_ -= step.words.size() * sizeof(uint64_t);
    apply(step);
    return true;
  }

  void clear() {
    newest_.clear();
    newest_.shrink_to_fit();
    older_.clear();
    used_ = 0;
  }
  size_t count() const { return newest_.empty() ? 0 : older_.size() + 1; }
  size_t used() const { return used_; }

private:
  /// Runs of [equal words to skip | changed words << 32] followed by the changed words, xor-ed.
  struct Step {
    size_t size;
    std::vector<uint64_t> words;
  };

  /// Eight bytes at [word]; what lies past the end counts as zero.
  static uint64_t load(const std::vector<uint8_t> &bytes, size_t word) {
    uint64_t value = 0;
    const size_t at = word * 8;
    if (at < bytes.size()) std::memcpy(&value, bytes.data() + at, std::min<size_t>(8, bytes.size() - at));
    return value;
  }

  std::vector<uint64_t> difference(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) {
    const size_t words = (std::max(a.size(), b.size()) + 7) / 8;
    scratch_.clear();
    size_t at = 0;
    while (at < words) {
      const size_t start = at;
      while (at < words && load(a, at) == load(b, at)) ++at;
      if (at == words) break;
      const size_t header = scratch_.size(), skipped = at - start;
      scratch_.push_back(0);
      for (uint64_t changed; at < words && (changed = load(a, at) ^ load(b, at)) != 0; ++at) scratch_.push_back(changed);
      scratch_[header] = skipped | uint64_t(scratch_.size() - header - 1) << 32;
    }
    return scratch_; // a copy holds exactly what is needed
  }

  void apply(const Step &step) {
    newest_.resize((std::max(newest_.size(), step.size) + 7) / 8 * 8, 0);
    size_t at = 0;
    for (size_t i = 0; i < step.words.size();) {
      const uint64_t header = step.words[i++];
      at += uint32_t(header);
      for (uint64_t n = header >> 32; n > 0; --n, ++at, ++i) {
        uint64_t value;
        std::memcpy(&value, newest_.data() + at * 8, 8);
        value ^= step.words[i];
        std::memcpy(newest_.data() + at * 8, &value, 8);
      }
    }
    newest_.resize(step.size);
  }

  size_t budget_, used_ = 0;
  std::vector<uint8_t> newest_;
  std::deque<Step> older_;
  std::vector<uint64_t> scratch_;
};

/// Rewinding of one session, all on its own thread. Costs nothing while it is switched off.
class Rewinder {
public:
  /// A snapshot every [interval] frames; going back, one is shown for half as many: twice the speed.
  explicit Rewinder(int interval = 2) : interval_(interval) {}

  /// `rewind` switches the feature, `rewinding` is the held button. False for any other option.
  bool setOption(const std::string &key, const std::string &value) {
    if (key != "rewind" && key != "rewinding") return false;
    if (key == "rewinding") active_ = enabled_ && value == "true";
    else if (enabled_ = value == "true"; !enabled_) {
      active_ = false;
      buffer_.clear();
    }
    frame_ = 0;
    return true;
  }
  bool active() const { return active_; }

  /// Going back: true if the frame that follows must be drawn from [state]; false: keep the picture.
  bool step(std::vector<uint8_t> &state) {
    if (++frame_ < interval_ / 2) return false;
    frame_ = 0;
    return buffer_.pop(state);
  }
  /// Going on: [save] returns the state when it is time for a snapshot.
  template <typename Save> void capture(Save save) {
    if (!enabled_ || active_ || ++frame_ < interval_) return;
    frame_ = 0;
    buffer_.push(save());
  }
private:
  int interval_, frame_ = 0;
  bool enabled_ = false, active_ = false;
  RewindBuffer buffer_;
};
