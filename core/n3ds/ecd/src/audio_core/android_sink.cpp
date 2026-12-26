// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <functional>
#include <optional>
#include "android_sound.h"
#include "audio_core/android_sink.h"
#include "audio_core/audio_types.h"
#include "common/settings.h"

namespace AudioCore {

namespace {

/// The sound waits in the FIFO, which keeps about 10 ms, then in the buffer of the device.
int BufferMs() {
    constexpr u32 fifo_ms = 10;
    if (Settings::values.audio_low_latency.GetValue()) {
        return 0;
    }
    return static_cast<int>(std::max(Settings::values.audio_output_latency_ms.GetValue(), fifo_ms) -
                            fifo_ms);
}

} // namespace

struct AndroidSink::Impl {
    std::function<void(s16*, std::size_t)> cb;
    std::optional<emucored::SoundStream> stream; // last: it calls cb

    static void Play(void* user, s16* samples, s32 frames) {
        static_cast<Impl*>(user)->cb(samples, static_cast<std::size_t>(frames));
    }
};

AndroidSink::AndroidSink() : impl(std::make_unique<Impl>()) {}

AndroidSink::~AndroidSink() = default;

unsigned int AndroidSink::GetNativeSampleRate() const {
    return native_sample_rate;
}

void AndroidSink::SetCallback(std::function<void(s16*, std::size_t)> cb) {
    impl->stream.reset(); // it may be calling the old one
    impl->cb = std::move(cb);
    if (!impl->cb) {
        return;
    }
    impl->stream.emplace(emucored::openAndroidSound,
                         emucored::SoundFormat{.rate = static_cast<int>(native_sample_rate),
                                               .channels = 2,
                                               .bufferMs = BufferMs()},
                         &Impl::Play, impl.get());
    impl->stream->play(true);
}

void AndroidSink::SetPaused(bool paused) {
    if (impl->stream) {
        impl->stream->play(!paused);
    }
}

std::vector<std::string> ListAndroidDevices() {
    return {auto_device_name}; // Android chooses it
}

} // namespace AudioCore
