// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

namespace emucored {

// The ways to the sound of the system, best first. A device may open a stream and then not start it (seen with the fast
// way on a tablet: the start gives up after three seconds), so the next one is taken.
enum class SoundWay : int { Fast, Plain, Old, None };

struct SoundFormat {
    int rate = 48000;
    int channels = 2; // of 16 bit samples
    bool input = false;
    int bufferMs = 0; // how much sound waits in the system's buffer, 0 = as little as the device can do
};

// One stream of the system. All calls come from the stream's own thread, only the sink is called from the sound thread.
class SoundPort {
public:
    struct Sink {
        virtual ~Sink() = default;
        virtual void onSound(int16_t* samples, int32_t frames) = 0;
        virtual void onLost() = 0; // the device went away (headphones unplugged)
    };
    virtual ~SoundPort() = default; // closes
    virtual bool start() = 0;       // may block
    virtual void stop() = 0;
};

// Opens, starts, stops and replaces a stream on a thread of its own: the caller never waits for the system, and the sound
// comes back by itself when the device changes.
class SoundStream final : SoundPort::Sink {
public:
    using Opener = std::unique_ptr<SoundPort> (*)(SoundWay, const SoundFormat&, SoundPort::Sink&);
    using Callback = void (*)(void* user, int16_t* samples, int32_t frames);

    SoundStream(Opener opener, const SoundFormat& format, Callback callback, void* user)
        : opener_(opener), format_(format), callback_(callback), user_(user), thread_([this] { run(); }) {}

    ~SoundStream() override {
        {
            std::lock_guard lock(mutex_);
            quit_ = true;
        }
        changed_.notify_all();
        thread_.join();
    }

    void play(bool on) {
        {
            std::lock_guard lock(mutex_);
            if (wanted_ == on) return;
            wanted_ = on;
        }
        changed_.notify_all();
    }

    void setVolume(float volume) { volume_.store(volume, std::memory_order_relaxed); }

    SoundWay way() const { return way_.load(std::memory_order_relaxed); } // None while nothing plays

    // Where all streams of the process begin: what failed once is not tried again.
    static std::atomic<int>& firstWay(bool input = false) {
        static std::atomic<int> first[2]{};
        return first[input];
    }

    static constexpr std::chrono::milliseconds kSilenceLimit{1000};

private:
    void onSound(int16_t* samples, int32_t frames) override {
        if (!heard_.load(std::memory_order_relaxed)) heard_.store(true, std::memory_order_release);
        callback_(user_, samples, frames);
        const float volume = volume_.load(std::memory_order_relaxed);
        if (volume != 1.0f)
            for (int32_t i = 0; i < frames * format_.channels; i++)
                samples[i] = static_cast<int16_t>(static_cast<float>(samples[i]) * volume);
    }

    void onLost() override {
        lost_.store(true, std::memory_order_release);
        { std::lock_guard lock(mutex_); }
        changed_.notify_all();
    }

    void giveUp(SoundWay way) const {
        auto& first = firstWay(format_.input);
        int next = static_cast<int>(way) + 1, seen = first.load();
        while (seen < next && !first.compare_exchange_weak(seen, next)) {}
    }

    void run() {
        std::unique_ptr<SoundPort> port;
        SoundWay way = SoundWay::None;
        bool playing = false;
        std::unique_lock lock(mutex_);
        while (!quit_) {
            if (lost_.exchange(false, std::memory_order_acquire) && port) {
                lock.unlock();
                port.reset();
                if (!heard_.load(std::memory_order_acquire)) giveUp(way); // or it would be opened and lost for ever
                lock.lock();
                playing = false;
                way_.store(SoundWay::None, std::memory_order_relaxed);
                continue;
            }
            if (playing && !wanted_) {
                lock.unlock();
                port->stop();
                lock.lock();
                playing = false;
                way_.store(SoundWay::None, std::memory_order_relaxed);
                continue;
            }
            if (!playing && wanted_) {
                lock.unlock();
                const auto first = static_cast<SoundWay>(firstWay(format_.input).load());
                if (port && way < first) port.reset(); // opened before another stream found out that this way is dead
                if (!port && first != SoundWay::None) {
                    way = first;
                    port = opener_(way, format_, *this);
                }
                heard_.store(false, std::memory_order_relaxed);
                const bool started = port && port->start();
                if (!started && first != SoundWay::None) {
                    port.reset();
                    giveUp(way);
                }
                lock.lock();
                if (started) {
                    playing = true;
                    way_.store(way, std::memory_order_relaxed);
                    // it says that it started: does it also ask for sound?
                    changed_.wait_for(lock, kSilenceLimit, [this] { return quit_ || !wanted_ || lost_.load(); });
                    if (!quit_ && wanted_ && !lost_.load() && !heard_.load(std::memory_order_acquire)) {
                        lock.unlock();
                        port.reset();
                        giveUp(way);
                        lock.lock();
                        playing = false;
                        way_.store(SoundWay::None, std::memory_order_relaxed);
                    }
                } else if (first == SoundWay::None) {
                    // nothing works: begin again when the game wants sound the next time
                    firstWay(format_.input).store(0);
                    changed_.wait(lock, [this] { return quit_ || !wanted_; });
                }
                continue;
            }
            changed_.wait(lock);
        }
        lock.unlock();
        port.reset();
    }

    const Opener opener_;
    const SoundFormat format_;
    const Callback callback_;
    void* const user_;
    std::atomic<float> volume_{1.0f};
    std::atomic<SoundWay> way_{SoundWay::None};
    std::atomic<bool> heard_{false}, lost_{false};
    std::mutex mutex_;
    std::condition_variable changed_;
    bool wanted_ = false, quit_ = false;
    std::thread thread_; // last: it uses everything above
};

} // namespace emucored
