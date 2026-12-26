// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include "audio_core/input.h"

namespace AudioCore {

/// The microphone of the device through AAudio (core/common/sound_stream.h).
class AndroidInput final : public Input {
public:
    AndroidInput();
    ~AndroidInput() override;

    void StartSampling(const InputParameters& params) override;
    void StopSampling() override;
    bool IsSampling() override;
    void AdjustSampleRate(u32 sample_rate) override;
    Samples Read() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace AudioCore
