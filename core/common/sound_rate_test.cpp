// SPDX-License-Identifier: GPL-3.0-or-later
#include "sound_rate.h"

#include <cstdio>
#include <cstdlib>
#include <random>

static void check(bool right, const char* what) {
    if (right) return;
    std::printf("wrong: %s\n", what);
    std::exit(1);
}

struct Tone {
    double step;
    int64_t at = 0;
    void operator()(int16_t* samples, int32_t frames) {
        for (int32_t i = 0; i < frames; i++, at++) {
            samples[2 * i] = static_cast<int16_t>(std::lrint(12000 * std::sin(step * static_cast<double>(at))));
            samples[2 * i + 1] = static_cast<int16_t>(-samples[2 * i]);
        }
    }
};

// How far below a tone everything else is, in dB: the tone is fitted and taken away.
static double clean(int from, int to, double hertz) {
    emucored::SoundRate rate(from, to, 2);
    Tone tone{2 * M_PI * hertz / from};
    std::vector<int16_t> out(2 * to);
    rate.make(out.data(), to, tone);
    const double step = 2 * M_PI * hertz / to;
    double s = 0, c = 0, all = 0;
    const int begin = 200, count = to - begin;
    for (int i = begin; i < to; i++) s += out[2 * i] * std::sin(step * i), c += out[2 * i] * std::cos(step * i);
    s *= 2.0 / count, c *= 2.0 / count;
    for (int i = begin; i < to; i++) {
        const double rest = out[2 * i] - s * std::sin(step * i) - c * std::cos(step * i);
        all += rest * rest;
        check(std::abs(out[2 * i] + out[2 * i + 1]) <= 1, "the channels are kept apart");
    }
    const double level = std::sqrt(s * s + c * c);
    if (hertz < 9000) check(level > 11600 && level < 12200, "the tone keeps its strength");
    return 20 * std::log10(level / std::sqrt(2.0) / std::sqrt(all / count));
}

int main() {
    for (const auto& [from, to] : {std::pair{32728, 48000}, {32768, 48000}, {48000, 44100}, {32728, 44100}, {32728, 192000}, {8000, 48000}})
        for (double hertz : {200.0, 1000.0, 3000.0}) {
            const double quiet = clean(from, to, hertz);
            std::printf("%d -> %d, %.0f Hz: %.0f dB\n", from, to, hertz, quiet);
            check(quiet > 60, "a tone stays a tone");
        }
    check(clean(32728, 48000, 9000) > 55, "high tones stay clean");

    // the size of the pieces the system asks for changes nothing, and no frame is lost or read twice
    std::mt19937 random(1);
    std::vector<int16_t> whole(2 * 48000), pieces(2 * 48000);
    emucored::SoundRate a(32728, 48000, 2), b(32728, 48000, 2);
    Tone x{0.1}, y{0.1};
    a.make(whole.data(), 48000, x);
    for (int at = 0; at < 48000;) {
        const int count = std::min<int>(48000 - at, 1 + random() % 700);
        b.make(pieces.data() + 2 * at, count, y);
        at += count;
    }
    check(whole == pieces, "pieces give the same sound");
    check(std::abs(x.at - 32728) <= 1 && x.at == y.at, "a second takes a second");
    std::printf("sound_rate OK\n");
}
