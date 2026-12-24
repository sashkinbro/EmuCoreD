// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_reserve.h"

#include <cstdio>
#include <cstdlib>

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

int main() {
    emucored::AudioReserve reserve;
    CHECK(reserve.targetMs() == 20);
    CHECK(!reserve.refill(0, 16.7));           // even frames: nothing to do
    CHECK(reserve.refill(1, 16.7) && reserve.targetMs() == 25);
    CHECK(!reserve.refill(1, 16.7));           // the same gap counts once
    CHECK(reserve.refill(2, 300) && reserve.targetMs() == 25); // a stall refills but does not grow
    for (uint32_t dry = 3; dry < 20; ++dry) CHECK(reserve.refill(dry, 20));
    CHECK(reserve.targetMs() == 45);
    reserve.restart(50);
    CHECK(!reserve.refill(50, 16.7) && reserve.targetMs() == 45);

    emucored::BurstBuffer buffer;
    CHECK(buffer.open(192, 1600, 0) == 384);
    CHECK(buffer.grow(0) == 0);
    CHECK(buffer.grow(3) == 576);              // several gaps at once are one step
    CHECK(buffer.grow(3) == 0);
    for (int32_t gaps = 4; gaps < 20; ++gaps) buffer.grow(gaps);
    CHECK(buffer.grow(100) == 0);              // at the limit
    CHECK(buffer.open(2048, 1600, 7) == 4096); // a long burst still gets two
    CHECK(buffer.grow(7) == 0);
    std::printf("PASS\n");
}
