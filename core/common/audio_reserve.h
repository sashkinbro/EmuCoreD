// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>

namespace emucored {

// How much sound waits in our queue when the next frame of the console arrives. A fixed reserve has
// to be large enough for the slowest phone and delays the sound on all the others, so it starts small
// and grows only where the sound really ran dry.
class AudioReserve {
public:
    static constexpr double kFirstMs = 20, kLastMs = 45, kStepMs = 5;
    // A longer pause between two frames is a stop of the game (a state, a shader, the menu) rather than
    // uneven frames: no reserve worth having covers it.
    static constexpr double kStallMs = 60;

    double targetMs() const { return target_; }

    // Call before every write. ranDry counts the times playback found the queue empty.
    // Returns whether the reserve has to be put back first: without it the queue would stay at zero and
    // run dry again on every frame.
    bool refill(uint32_t ranDry, double sinceLastWriteMs) {
        if (ranDry == seen_) return false;
        seen_ = ranDry;
        if (sinceLastWriteMs < kStallMs) target_ = std::min(kLastMs, target_ + kStepMs);
        return true;
    }
    void restart(uint32_t ranDry) { seen_ = ranDry; }

private:
    double target_ = kFirstMs;
    uint32_t seen_ = 0;
};

// The buffer of the system, in the same way: two bursts at first, one more after each gap it reports.
class BurstBuffer {
public:
    int32_t open(int32_t burst, int32_t limit, int32_t gaps, int32_t first = 0) {
        burst_ = std::max(1, burst);
        limit_ = std::max(limit, 2 * burst_);
        size_ = std::max(2 * burst_, first);
        gaps_ = gaps;
        return size_;
    }
    // The size to ask for now, or 0 to leave it.
    int32_t grow(int32_t gaps) {
        if (gaps <= gaps_) return 0;
        gaps_ = gaps;
        if (size_ >= limit_) return 0;
        size_ = std::min(limit_, size_ + burst_);
        return size_;
    }

private:
    int32_t burst_ = 1, limit_ = 0, size_ = 0, gaps_ = 0;
};

} // namespace emucored
