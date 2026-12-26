// SPDX-License-Identifier: GPL-3.0-or-later
#include "sound_mixer.h"

#include <cstdio>
#include <cstdlib>

using namespace emucored;

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

namespace {

// a stream that asks for sound only when the test says so
SoundPort::Sink* g_sink = nullptr;
std::atomic<int> g_starts{0}, g_stops{0};
struct HandPort final : SoundPort {
    bool start() override { g_starts++; return true; }
    void stop() override { g_stops++; }
};
std::unique_ptr<SoundPort> open(SoundWay, const SoundFormat&, SoundPort::Sink& sink) {
    g_sink = &sink;
    return std::make_unique<HandPort>();
}
template<typename Condition> bool soon(Condition condition) {
    for (int i = 0; i < 900; i++) {
        if (condition()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

} // namespace

int main() {
    { // the queue: order over the end of its memory, all or nothing
        SoundQueue queue(2, 300);
        int next = 0, expected = 0;
        for (int round = 0; round < 50; round++) {
            int16_t in[96 * 2];
            for (int i = 0; i < 96; i++) in[i * 2] = in[i * 2 + 1] = static_cast<int16_t>(next++);
            CHECK(queue.write(in, 96));
            int32_t out[96 * 2] = {};
            CHECK(queue.addTo(out, 96, 1.0f) == 96);
            for (int i = 0; i < 96; i++, expected++)
                if (round >= 2) CHECK(out[i * 2] == expected && out[i * 2 + 1] == expected); // the first ones fade in
        }
        int16_t block[100 * 2] = {};
        CHECK(queue.write(block, 100) && queue.write(block, 100) && queue.write(block, 100));
        CHECK(!queue.write(block, 1) && queue.waiting() == 300);
    }
    { // no edges where the sound ends and where it comes back
        SoundQueue queue(1, 4096);
        std::vector<int16_t> loud(1000, 20000);
        CHECK(queue.write(loud.data(), 1000));
        std::vector<int32_t> out(2000, 0);
        CHECK(queue.addTo(out.data(), 1500, 1.0f) == 1000);
        CHECK(queue.write(loud.data(), 500));
        CHECK(queue.addTo(out.data() + 1500, 500, 1.0f) == 500);
        CHECK(out[500] == 20000 && out[1200] == 0 && out[1900] == 20000 && std::abs(out[0]) <= 200);
        for (size_t i = 1; i < out.size(); i++) CHECK(std::abs(out[i] - out[i - 1]) <= 200);
    }
    { // two sources in one stream
        SoundMixer mixer(open, {});
        auto tv = mixer.add(2000), pad = mixer.add(2000);
        std::vector<int16_t> loud(2000 * 2, 20000);
        tv->queue.write(loud.data(), 1000);
        pad->queue.write(loud.data(), 1000);
        pad->volume = 0.25f;
        mixer.play(*tv, true);
        mixer.play(*pad, true);
        mixer.play(*pad, true);
        CHECK(soon([] { return g_starts == 1; }));
        int16_t out[500 * 2];
        g_sink->onSound(out, 500);
        CHECK(out[999] == 25000);
        pad->volume = 1.0f;
        g_sink->onSound(out, 500);
        CHECK(out[999] == 32767); // too loud together: at the limit, not around it
        CHECK(tv->gaps == 0);
        g_sink->onSound(out, 500);
        g_sink->onSound(out, 500);
        CHECK(tv->gaps == 1 && tv->missingFrames == 500); // a gap counts once
        mixer.play(*tv, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        CHECK(g_stops == 0); // the other one still plays
        mixer.remove(pad);
        CHECK(soon([] { return g_stops >= 1; }));
        CHECK(g_starts == 1);
    }
    std::puts("sound_mixer_test OK");
}
