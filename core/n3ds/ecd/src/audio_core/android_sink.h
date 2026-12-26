// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <string>
#include <vector>
#include "audio_core/sink.h"

namespace AudioCore {

/// AAudio, or OpenSL ES where that does not work (core/common/sound_stream.h).
class AndroidSink final : public Sink {
public:
    AndroidSink();
    ~AndroidSink() override;

    unsigned int GetNativeSampleRate() const override;
    void SetCallback(std::function<void(s16*, std::size_t)> cb) override;
    void SetPaused(bool paused) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

std::vector<std::string> ListAndroidDevices();

} // namespace AudioCore
