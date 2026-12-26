// SPDX-License-Identifier: GPL-3.0-or-later
#include "sound_stream.h"

#include <cstdio>
#include <cstdlib>

using namespace emucored;
using namespace std::chrono_literals;

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

namespace {

enum class Kind { Works, NoOpen, NoStart, Mute, Lost };
Kind g_kind[3];
std::chrono::milliseconds g_startTime{0};
std::atomic<int> g_opened[3], g_alive{0};
std::atomic<SoundPort::Sink*> g_sink{nullptr};
std::atomic<int16_t> g_last{0};

struct FakePort final : SoundPort {
    explicit FakePort(Kind kind, Sink& sink) : kind(kind), sink(sink) { g_alive++; }
    ~FakePort() override { stop(); g_alive--; }
    bool start() override {
        std::this_thread::sleep_for(g_startTime);
        if (kind == Kind::NoStart) return false;
        if (kind == Kind::Mute) return true;
        if (kind == Kind::Lost) { sink.onLost(); return true; }
        running = true;
        g_sink = &sink;
        thread = std::thread([this] {
            while (running) {
                int16_t samples[8] = {1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000};
                sink.onSound(samples, 4);
                g_last = samples[7];
                std::this_thread::sleep_for(1ms);
            }
        });
        return true;
    }
    void stop() override {
        running = false;
        if (thread.joinable()) thread.join();
    }
    Kind kind;
    Sink& sink;
    std::atomic<bool> running{false};
    std::thread thread;
};

std::unique_ptr<SoundPort> open(SoundWay way, const SoundFormat&, SoundPort::Sink& sink) {
    const int index = static_cast<int>(way);
    g_opened[index]++;
    return g_kind[index] == Kind::NoOpen ? nullptr : std::make_unique<FakePort>(g_kind[index], sink);
}

std::atomic<int> g_calls{0};
void feed(void*, int16_t*, int32_t) { g_calls++; }

template<typename Condition> bool within(std::chrono::milliseconds limit, Condition condition) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > end) return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

void setUp(Kind fast, Kind plain, Kind old) {
    g_kind[0] = fast; g_kind[1] = plain; g_kind[2] = old;
    for (auto& count : g_opened) count = 0;
    g_calls = 0;
    g_startTime = 0ms;
    SoundStream::firstWay() = 0;
}

} // namespace

int main() {
    { // the usual device: the best way, volume, pause and going on with the same stream
        setUp(Kind::Works, Kind::Works, Kind::Works);
        SoundStream stream(open, {}, feed, nullptr);
        stream.play(true);
        CHECK(within(2s, [] { return g_calls > 5; }));
        CHECK(within(2s, [&] { return stream.way() == SoundWay::Fast; }));
        CHECK(within(2s, [] { return g_last == 1000; }));
        stream.setVolume(0.5f);
        CHECK(within(2s, [] { return g_last == 500; }));
        stream.play(false);
        CHECK(within(2s, [&] { return stream.way() == SoundWay::None; }));
        const int before = g_calls;
        std::this_thread::sleep_for(20ms);
        CHECK(g_calls == before);
        stream.play(true);
        CHECK(within(2s, [&] { return g_calls > before + 5; }));
        CHECK(g_opened[0] == 1 && g_opened[1] == 0);
        // headphones pulled out: a new stream of the same way
        g_sink.load()->onLost();
        CHECK(within(2s, [] { return g_opened[0] == 2; }));
        const int after = g_calls;
        CHECK(within(2s, [&] { return g_calls > after + 5; }));
        CHECK(g_opened[1] == 0);
    }
    CHECK(g_alive == 0);
    { // the tablet: opens, does not start, and takes its time to say so. Nobody waits for it, and nobody tries it twice
        setUp(Kind::NoStart, Kind::Works, Kind::Works);
        g_startTime = 200ms;
        const auto begin = std::chrono::steady_clock::now();
        SoundStream tv(open, {}, feed, nullptr);
        tv.play(true);
        CHECK(std::chrono::steady_clock::now() - begin < 100ms);
        CHECK(within(3s, [&] { return tv.way() == SoundWay::Plain; }));
        SoundStream pad(open, {}, feed, nullptr);
        pad.play(true);
        CHECK(within(3s, [&] { return pad.way() == SoundWay::Plain; }));
        CHECK(g_opened[0] == 1 && g_opened[1] == 2);
    }
    { // does not open, then says that it plays but never asks for sound
        setUp(Kind::NoOpen, Kind::Mute, Kind::Works);
        SoundStream stream(open, {}, feed, nullptr);
        stream.play(true);
        CHECK(within(5s, [&] { return stream.way() == SoundWay::Old && g_calls > 5; }));
    }
    { // lost as soon as it starts, before it asked for anything: not for ever
        setUp(Kind::Lost, Kind::Works, Kind::Works);
        SoundStream stream(open, {}, feed, nullptr);
        stream.play(true);
        CHECK(within(3s, [&] { return stream.way() == SoundWay::Plain; }));
        CHECK(g_opened[0] == 1);
    }
    { // nothing works: no endless attempts, and another chance with the next start
        setUp(Kind::NoStart, Kind::NoOpen, Kind::NoStart);
        SoundStream stream(open, {}, feed, nullptr);
        stream.play(true);
        CHECK(within(3s, [] { return g_opened[2] == 1; }));
        std::this_thread::sleep_for(50ms);
        CHECK(g_opened[0] == 1 && g_opened[1] == 1 && g_opened[2] == 1 && stream.way() == SoundWay::None);
        g_kind[0] = Kind::Works;
        stream.play(false);
        std::this_thread::sleep_for(20ms);
        stream.play(true);
        CHECK(within(3s, [&] { return stream.way() == SoundWay::Fast; }));
    }
    CHECK(g_alive == 0);
    std::puts("sound_stream_test OK");
}
