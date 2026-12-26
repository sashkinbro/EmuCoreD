// SPDX-License-Identifier: GPL-3.0-or-later
#include <optional>
#include <utility>
#include "android_sound.h"
#include "audio_core/android_input.h"
#include "common/logging/log.h"
#include "common/threadsafe_queue.h"

namespace AudioCore {

struct AndroidInput::Impl {
    Common::SPSCQueue<Samples> sound;
    bool bytes = false;                          // 8 bits per sample
    std::optional<emucored::SoundStream> stream; // last: it fills the queue

    static void Hear(void* user, s16* samples, s32 frames) {
        auto* self = static_cast<Impl*>(user);
        const u8* data = reinterpret_cast<const u8*>(samples);
        Samples part;
        if (self->bytes) {
            part.resize(static_cast<std::size_t>(frames));
            for (std::size_t i = 0; i < part.size(); i++) {
                part[i] = data[i * 2 + 1];
            }
        } else {
            part.assign(data, data + static_cast<std::size_t>(frames) * 2);
        }
        self->sound.Push(std::move(part));
    }
};

AndroidInput::AndroidInput() : impl(std::make_unique<Impl>()) {}

AndroidInput::~AndroidInput() = default;

void AndroidInput::StartSampling(const InputParameters& params) {
    if (IsSampling()) {
        return;
    }
    if (params.sign == Signedness::Unsigned) {
        LOG_WARNING(Audio, "The game asked for unsigned samples and gets signed ones.");
    }
    parameters = params;
    impl->bytes = params.sample_size == 8;
    impl->stream.emplace(emucored::openAndroidSound,
                         emucored::SoundFormat{.rate = static_cast<int>(params.sample_rate),
                                               .channels = 1,
                                               .input = true},
                         &Impl::Hear, impl.get());
    impl->stream->play(true);
}

void AndroidInput::StopSampling() {
    impl->stream.reset();
}

bool AndroidInput::IsSampling() {
    return impl->stream.has_value();
}

void AndroidInput::AdjustSampleRate(u32 sample_rate) {
    if (!IsSampling()) {
        return;
    }
    auto changed = parameters;
    changed.sample_rate = sample_rate;
    StopSampling();
    StartSampling(changed);
}

Samples AndroidInput::Read() {
    Samples samples;
    Samples part;
    while (IsSampling() && impl->sound.Pop(part)) {
        samples.insert(samples.end(), part.begin(), part.end());
    }
    return samples;
}

} // namespace AudioCore
