// SPDX-License-Identifier: GPL-3.0-or-later
#include "display_clock.h"

#include <cstdio>
#include <cstdlib>

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

int main() {
    using namespace emucored;
    const auto near = [](double a, double b) { return std::abs(a - b) < 1; };
    constexpr double kDs = 16'715'000;                                    // 59.83 Hz
    CHECK(near(DisplayFramePeriodNs(1e9 / 60, kDs), 1e9 / 60));
    CHECK(near(DisplayFramePeriodNs(1e9 / 120, kDs), 1e9 / 60));          // two refreshes a frame
    CHECK(near(DisplayFramePeriodNs(1e9 / 180, kDs), 1e9 / 60));
    CHECK(DisplayFramePeriodNs(1e9 / 90, kDs) == 0);                      // one and a half: no even way
    CHECK(DisplayFramePeriodNs(1e9 / 144, kDs) == 0);
    CHECK(DisplayFramePeriodNs(1e9 / 30, kDs) == 0);
    CHECK(DisplayFramePeriodNs(0, kDs) == 0 && DisplayFramePeriodNs(1e9 / 60, 0) == 0);

    const DisplayRefresh refresh{1'000'000'000, 10'000'000};
    CHECK(near(DisplayPhaseNs(1'000'000'000, refresh), 0));
    CHECK(near(DisplayPhaseNs(1'053'000'000, refresh), 3'000'000));
    CHECK(near(DisplayPhaseNs(1'058'000'000, refresh), -2'000'000));
    CHECK(near(DisplayPhaseNs(942'000'000, refresh), 2'000'000));         // before the known refresh

    CHECK(near(RefinedRefreshNs(0, 500'100'000, 16'650'000), 500'100'000.0 / 30));
    CHECK(RefinedRefreshNs(0, 500'000'000, 16'000'000) == 0);             // the rate has changed
    CHECK(RefinedRefreshNs(5, 5, 16'000'000) == 0);

    // A timer that starts anywhere ends up at the refresh, and keeps the period of the display.
    double next = 1'004'900'000;
    for (int frame = 0; frame < 400; ++frame) {
        next += DisplayFramePeriodNs(refresh.period_ns, 10'030'000);
        next -= DisplayPhaseNs(static_cast<int64_t>(next), refresh) / 32;
    }
    CHECK(std::abs(DisplayPhaseNs(static_cast<int64_t>(next), refresh)) < 1000);

    // A free timer: the pictures come out 3 ms after its frames, wherever these begin.
    for (const double start : {0.0, 2e6, 4.9e6, 8e6}) {
        PresentPlace place;
        double time = 1e9 + start;
        for (int frame = 0; frame < 4000; ++frame) {
            place.Note(static_cast<int64_t>(time + 3e6), refresh);
            time += 10'010'000 + place.CorrectionNs(10'010'000, refresh, 0.25);
        }
        CHECK(std::abs(DisplayPhaseNs(static_cast<int64_t>(time + 3e6), refresh) - 2.5e6) < 20000);
    }
    CHECK(PresentPlace{}.CorrectionNs(20'000'000, {0, 1e9 / 60}, 0.25) == 0); // 50 Hz on a 60 Hz display
    std::puts("display_clock_test: ok");
}
