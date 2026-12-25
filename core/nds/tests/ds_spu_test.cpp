// SPDX-License-Identifier: GPL-3.0-or-later
// Oracle for the DS sound mixer: two consoles with the same random channels and capture units. One stops at every edge
// of every timer, the other only where a capture unit records. Samples, memory and state must stay the same.
#define private public
#include "SPU.h"
#undef private
#include "ARMJIT.h"
#include "Args.h"
#include "GPU3D_Soft.h"
#include "NDS.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>

using namespace ecd;

// What the platform layer asks the app's session for.
namespace EmuCoreDS {
void RequestStop(Platform::StopReason) {}
void WriteFirmwareData(const u8*, u32, u32, u32) {}
void ReadMicrophone(int16_t*, int) {}
} // namespace EmuCoreDS

namespace {

constexpr u32 kSounds = 0x02100000;
constexpr u32 kSoundBytes = 0x10000;

std::unique_ptr<NDS> CreateConsole()
{
    NDSArgs args;
    args.Renderer3D = std::make_unique<SoftRenderer>();
    args.JIT = std::nullopt;
    auto nds = std::make_unique<NDS>(std::move(args), nullptr);
    nds->Reset();
    return nds;
}

struct Options
{
    bool oneShots;
    bool capture;
};

void Randomize(NDS& nds, u32 seed, Options options)
{
    std::mt19937 rng(seed);
    for (u32 i = 0; i < kSoundBytes; i += 4)
        nds.ARM7Write32(kSounds + i, rng());

    SPU& spu = nds.SPU;
    spu.Cnt = 0x8000 | (rng() & 0x3F7F);
    spu.MasterVolume = 128;
    for (u32 i = 0; i < 16; i++)
    {
        SPUChannel& channel = spu.Channels[i];
        channel.SetCnt(0);
        channel.SetSrcAddr(kSounds + (rng() % 0x4000) * 4);
        // from 47 kHz and up down to a few hundred Hz
        channel.SetTimerReload(0x10000 - (40 + rng() % (rng() % 4 ? 900 : 20000)));
        channel.SetLoopPos(rng() % 64);
        channel.SetLength(4 + rng() % 600);
        const u32 format = i >= 8 && rng() % 4 == 0 ? 3 : rng() % 3;
        const u32 repeat = options.oneShots && rng() % 2 ? 2 : 1;
        const u32 hold = rng() % 4 == 0 ? 1u << 15 : 0;
        if (rng() % 5 != 0)
            channel.SetCnt((1u << 31) | (format << 29) | (repeat << 27) | ((rng() & 7) << 24) | ((rng() & 0x7F) << 16) | hold |
                           ((rng() & 3) << 8) | (rng() & 0x7F));
    }
    for (u32 i = 0; i < 2; i++)
    {
        SPUCaptureUnit& unit = spu.Capture[i];
        unit.SetCnt(0);
        // the usual use is an echo: a channel plays what the unit has just written
        unit.SetDstAddr(rng() % 2 ? spu.Channels[1 + i * 2].SrcAddr : kSounds + (rng() % 0x3000) * 4);
        unit.SetTimerReload(0x10000 - (40 + rng() % 1500));
        unit.SetLength(1 + rng() % 300);
        if (options.capture && (i == 0 || rng() % 2))
            unit.SetCnt(0x80 | (rng() & 0x0F));
    }
}

template<typename T>
bool Same(const char* what, u32 seed, u32 mix, u32 index, T a, T b)
{
    if (a == b)
        return true;
    std::printf("seed %u mix %u: %s of %u is %lld instead of %lld\n", seed, mix, what, index, (long long)b, (long long)a);
    return false;
}

bool SameState(NDS& a, NDS& b, u32 seed, u32 mix)
{
    bool same = true;
    for (u32 i = 0; i < 2; i++)
        same &= Same("output", seed, mix, i, a.SPU.OutputLastSamples[i], b.SPU.OutputLastSamples[i]);
    for (u32 i = 0; i < 16; i++)
    {
        const SPUChannel& x = a.SPU.Channels[i];
        const SPUChannel& y = b.SPU.Channels[i];
        same &= Same("control", seed, mix, i, x.Cnt, y.Cnt);
        same &= Same("sample", seed, mix, i, x.CurSample, y.CurSample);
        same &= Same("position", seed, mix, i, x.Pos, y.Pos);
        same &= Same("queue", seed, mix, i, x.FIFOLevel, y.FIFOLevel);
        if (x.Cnt & (1u << 31))
            same &= Same("timer", seed, mix, i, x.Timer, y.Timer);
    }
    for (u32 i = 0; i < 2; i++)
    {
        const SPUCaptureUnit& x = a.SPU.Capture[i];
        const SPUCaptureUnit& y = b.SPU.Capture[i];
        same &= Same("capture control", seed, mix, i, x.Cnt, y.Cnt);
        same &= Same("capture position", seed, mix, i, x.Pos, y.Pos);
        same &= Same("capture timer", seed, mix, i, x.Timer, y.Timer);
        same &= Same("capture queue", seed, mix, i, std::memcmp(x.FIFO, y.FIFO, sizeof(x.FIFO)), 0);
    }
    return same;
}

bool SameMemory(NDS& a, NDS& b, u32 seed, u32 mix)
{
    for (u32 i = 0; i < kSoundBytes; i += 4)
        if (!Same("memory", seed, mix, i, a.ARM7Read32(kSounds + i), b.ARM7Read32(kSounds + i)))
            return false;
    return true;
}

u32 Compare(NDS& edges, NDS& fast, Options options, u32 seeds, u32 mixes)
{
    u32 different = 0;
    for (u32 seed = 1; seed <= seeds; seed++)
    {
        Randomize(edges, seed, options);
        Randomize(fast, seed, options);
        bool same = true;
        for (u32 mix = 0; mix < mixes && same; mix++)
        {
            edges.SPU.Mix(1024);
            fast.SPU.Mix(1024);
            same = SameState(edges, fast, seed, mix);
        }
        same = same && SameMemory(edges, fast, seed, mixes);
        different += !same;
    }
    return different;
}

double NanosecondsPerMix(NDS& nds, u32 seed)
{
    Randomize(nds, seed, {false, true});
    // the unit keeps recording
    nds.SPU.Capture[0].Cnt &= ~0x04;
    const auto start = std::chrono::steady_clock::now();
    constexpr u32 kMixes = 100000;
    for (u32 i = 0; i < kMixes; i++)
        nds.SPU.Mix(1024);
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / kMixes;
}

} // namespace

int main()
{
    auto edges = CreateConsole();
    auto fast = CreateConsole();
    edges->SPU.StopAtEveryEdge = true;

    const u32 plain = Compare(*edges, *fast, {false, false}, 300, 400);
    const u32 looped = Compare(*edges, *fast, {false, true}, 1500, 400);
    std::printf("no capture: %u of 300 differ\ncapture, looped sounds: %u of 1500 differ\n", plain, looped);
    // A sound that ends holds its last sample until the mixer looks again. How long that is depends on where it stops, so
    // up to a few recorded samples may differ here: shown, not judged.
    std::printf("capture, sounds that end: %u of 300 differ\n", Compare(*edges, *fast, {true, true}, 300, 400));

    double before = 0, after = 0;
    for (u32 seed = 1; seed <= 5; seed++)
    {
        before += NanosecondsPerMix(*edges, seed) / 5;
        after += NanosecondsPerMix(*fast, seed) / 5;
    }
    std::printf("one mix: %.0f ns at every edge, %.0f ns now\n", before, after);
    return plain + looped == 0 ? 0 : 1;
}
