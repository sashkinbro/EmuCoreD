// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace emucored {

// Turns the sound of a console into the rate of the device (a 3DS plays at 32728 Hz): the quick way through Android takes
// no other rate. A windowed sinc of 16 samples, so the sound comes a quarter of a millisecond later at most.
class SoundRate {
public:
    SoundRate(int from, int to, int channels)
        : channels_(channels), step_((static_cast<uint64_t>(from) << 32) / static_cast<uint64_t>(to)), input_(static_cast<size_t>(kTaps + kBlock * (from / to + 1) + 1) * channels) {
        const double pass = std::min(1.0, static_cast<double>(to) / from) * 0.94; // what the slower side can hold
        for (int phase = 0; phase <= kPhases; phase++) {
            double sum = 0;
            std::array<double, kTaps> taps{};
            for (int tap = 0; tap < kTaps; tap++) {
                const double x = tap - (kTaps / 2 - 1) - static_cast<double>(phase) / kPhases;
                const double angle = 3.14159265358979323846 * x * pass;
                const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(angle) / angle;
                const double edge = x / (kTaps / 2);
                const double window = std::abs(edge) >= 1 ? 0.0 : bessel(7.0 * std::sqrt(1 - edge * edge)) / bessel(7.0);
                sum += taps[tap] = sinc * window;
            }
            for (int tap = 0; tap < kTaps; tap++) table_[phase][tap] = static_cast<float>(taps[tap] / sum);
        }
    }

    // pull(samples, frames) gives the next frames of the console, exactly as many as are asked for
    template <typename Pull> void make(int16_t* out, int32_t frames, Pull&& pull) {
        while (frames > 0) {
            const int32_t count = std::min(frames, kBlock);
            const int32_t fresh = static_cast<int32_t>((position_ + step_ * static_cast<uint64_t>(count)) >> 32);
            if (fresh > 0) pull(input_.data() + static_cast<size_t>(kTaps) * channels_, fresh);
            for (int32_t i = 0; i < count; i++) {
                position_ += step_;
                const int16_t* from = input_.data() + (position_ >> 32) * channels_;
                const uint32_t part = static_cast<uint32_t>(position_);
                const float* a = table_[part >> (32 - kPhaseBits)].data();
                const float* b = a + kTaps;
                const float between = static_cast<float>(part & ((1u << (32 - kPhaseBits)) - 1)) * (1.0f / (1u << (32 - kPhaseBits)));
                for (int channel = 0; channel < channels_; channel++) {
                    float sum = 0;
                    for (int tap = 0; tap < kTaps; tap++) sum += static_cast<float>(from[tap * channels_ + channel]) * (a[tap] + (b[tap] - a[tap]) * between);
                    *out++ = static_cast<int16_t>(std::lrintf(std::clamp(sum, -32768.0f, 32767.0f)));
                }
            }
            position_ &= 0xffffffffu;
            std::memmove(input_.data(), input_.data() + static_cast<size_t>(fresh) * channels_, static_cast<size_t>(kTaps) * channels_ * sizeof(int16_t));
            frames -= count;
        }
    }

private:
    static constexpr int kTaps = 16, kPhaseBits = 8, kPhases = 1 << kPhaseBits;
    static constexpr int32_t kBlock = 256;

    static double bessel(double x) {
        double sum = 1, term = 1;
        for (int k = 1; k < 24; k++) sum += term *= (x / 2 / k) * (x / 2 / k);
        return sum;
    }

    const int channels_;
    const uint64_t step_;
    uint64_t position_ = 0;       // in input frames, 32 bits behind the point
    std::vector<int16_t> input_;  // the last kTaps frames, then the fresh ones
    std::array<std::array<float, kTaps>, kPhases + 1> table_;
};

} // namespace emucored
