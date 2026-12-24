// SPDX-License-Identifier: GPL-3.0-or-later
// bsnes draws the lines of a frame side by side with OpenMP, which the Android build does not have. With Mode 7 at a
// high resolution one line is up to 25600 points, too much for a single core. The helpers sleep between frames.
#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

class EmuCoreDLinePool {
public:
    static EmuCoreDLinePool& instance() { static EmuCoreDLinePool pool; return pool; }

    // Calls work(i) for every i below count, on this thread and the helpers. Returns when all of them are done.
    template<typename Work> void run(unsigned count, const Work& work) {
        if(helpers.empty()) { for(unsigned i = 0; i < count; i++) work(i); return; }
        {
            std::lock_guard lock(mutex);
            call = [](const void* context, unsigned i) { (*static_cast<const Work*>(context))(i); };
            context = &work;
            total = count;
            next.store(0, std::memory_order_relaxed);
            busy = (unsigned)helpers.size();
            round++;
        }
        wake.notify_all();
        take();
        std::unique_lock lock(mutex);
        done.wait(lock, [this] { return busy == 0; });
    }

    ~EmuCoreDLinePool() {
        { std::lock_guard lock(mutex); stop = true; }
        wake.notify_all();
        for(auto& helper : helpers) helper.join();
    }

private:
    EmuCoreDLinePool() {
        const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
        const unsigned count = std::min(3u, cores - 1);
        for(unsigned i = 0; i < count; i++) helpers.emplace_back([this] { serve(); });
    }

    void take() {
        for(unsigned i; (i = next.fetch_add(1, std::memory_order_relaxed)) < total;) call(context, i);
    }

    void serve() {
        unsigned seen = 0;
        std::unique_lock lock(mutex);
        for(;;) {
            wake.wait(lock, [&] { return stop || round != seen; });
            if(stop) return;
            seen = round;
            lock.unlock();
            take();
            lock.lock();
            if(--busy == 0) done.notify_one();
        }
    }

    std::mutex mutex;
    std::condition_variable wake, done;
    std::vector<std::thread> helpers;
    void (*call)(const void*, unsigned) = nullptr;
    const void* context = nullptr;
    std::atomic<unsigned> next{0};
    unsigned total = 0, busy = 0, round = 0;
    bool stop = false;
};
