// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sound_stream.h"

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

namespace emucored {

// Sound that waits to be played: one thread writes, one reads, nobody locks. The end of the sound fades out and what
// comes after a gap fades in: a hard edge clicks.
class SoundQueue {
public:
    SoundQueue(int channels, size_t frames) : channels_(channels), capacity_(frames), samples_(frames * channels) {}

    size_t waiting() const { return written_.load(std::memory_order_acquire) - read_.load(std::memory_order_acquire); }

    // All or nothing.
    bool write(const int16_t* from, size_t frames) {
        const size_t written = written_.load(std::memory_order_relaxed);
        if (written - read_.load(std::memory_order_acquire) + frames > capacity_) return false;
        const size_t at = written % capacity_, first = std::min(frames, capacity_ - at);
        std::copy_n(from, first * channels_, samples_.begin() + at * channels_);
        std::copy_n(from + first * channels_, (frames - first) * channels_, samples_.begin());
        written_.store(written + frames, std::memory_order_release);
        return true;
    }

    // Adds what waits to `to` (as many channels as the queue has) and returns the frames that were there.
    size_t addTo(int32_t* to, size_t frames, float volume) {
        constexpr float kStep = 1.0f / 128.0f; // 2.7 ms
        const size_t read = read_.load(std::memory_order_relaxed);
        const size_t filled = std::min(frames, written_.load(std::memory_order_acquire) - read);
        for (size_t i = 0; i < filled; i++) {
            const int16_t* frame = &samples_[(read + i) % capacity_ * channels_];
            const float gain = volume * fade_;
            for (int c = 0; c < channels_; c++) {
                last_[c] = frame[c] * gain;
                to[i * channels_ + c] += static_cast<int32_t>(last_[c]);
            }
            fade_ = std::min(fade_ + kStep, 1.0f);
        }
        read_.store(read + filled, std::memory_order_release);
        if (filled) tail_ = 1.0f;
        if (filled < frames) {
            for (size_t i = filled; i < frames && tail_ > 0.0f; i++) {
                tail_ = std::max(tail_ - kStep, 0.0f);
                for (int c = 0; c < channels_; c++) to[i * channels_ + c] += static_cast<int32_t>(last_[c] * tail_);
            }
            fade_ = 0.0f;
        }
        return filled;
    }

private:
    const int channels_;
    const size_t capacity_;
    std::vector<int16_t> samples_;
    std::atomic<size_t> written_{0}, read_{0};
    float fade_ = 0.0f, tail_ = 0.0f; // the reader's
    std::array<float, 2> last_{};
};

// Several queues of one format in a single stream of the system: each stream more is a thread that wakes the processor
// some hundred times in a second.
class SoundMixer {
public:
    class Source {
    public:
        Source(const SoundFormat& format, size_t frames) : queue(format.channels, frames) {}
        SoundQueue queue;
        std::atomic<float> volume{1.0f};
        std::atomic<uint32_t> gaps{0}, missingFrames{0}; // times the queue ran dry in the middle of the sound, and by how much
        std::atomic<bool> playing{false};

    private:
        friend SoundMixer;
        bool silent_ = true;
    };

    SoundMixer(SoundStream::Opener opener, const SoundFormat& format)
        : format_(format), stream_(opener, format, [](void* user, int16_t* samples, int32_t frames) { static_cast<SoundMixer*>(user)->mix(samples, frames); }, this) {}

    std::shared_ptr<Source> add(size_t frames) {
        auto source = std::make_shared<Source>(format_, frames);
        std::lock_guard lock(mutex_);
        sources_.push_back(source);
        return source;
    }
    void remove(const std::shared_ptr<Source>& source) {
        std::lock_guard lock(mutex_);
        source->playing = false;
        std::erase(sources_, source);
        update();
    }
    void play(Source& source, bool on) {
        if (source.playing.load() == on) return;
        std::lock_guard lock(mutex_);
        source.playing = on;
        update();
    }
    const SoundFormat& format() const { return format_; }
    SoundWay way() const { return stream_.way(); }

private:
    void update() {
        stream_.play(std::any_of(sources_.begin(), sources_.end(), [](const auto& source) { return source->playing.load(); }));
    }
    void mix(int16_t* samples, int32_t frames) {
        const size_t count = static_cast<size_t>(frames) * format_.channels;
        if (sum_.size() < count) sum_.resize(count);
        std::fill_n(sum_.begin(), count, 0);
        {
            std::lock_guard lock(mutex_); // held elsewhere only to add and to remove
            for (const auto& source : sources_) {
                if (!source->playing.load(std::memory_order_relaxed)) continue;
                const size_t filled = source->queue.addTo(sum_.data(), frames, source->volume.load(std::memory_order_relaxed));
                const bool dry = filled != static_cast<size_t>(frames);
                if (dry && !source->silent_) {
                    source->gaps.fetch_add(1, std::memory_order_relaxed);
                    source->missingFrames.fetch_add(static_cast<uint32_t>(frames - filled), std::memory_order_relaxed);
                }
                source->silent_ = dry;
            }
        }
        for (size_t i = 0; i < count; i++) samples[i] = static_cast<int16_t>(std::clamp(sum_[i], -32768, 32767));
    }

    const SoundFormat format_;
    std::mutex mutex_;
    std::vector<std::shared_ptr<Source>> sources_;
    std::vector<int32_t> sum_;
    SoundStream stream_; // last: its thread uses everything above
};

} // namespace emucored
