// SPDX-License-Identifier: GPL-3.0-or-later
// Plays a real game twice, without and with run-ahead: the game itself must not notice any difference,
// and the picture must be the one that comes N frames later. Arguments: game, writable directory,
// and for the Virtual Boy options as key=value.
#include "session.cpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#if defined(RUN_AHEAD_NES)
static constexpr const char *PLATFORM = "NES";
static const int16_t *sound(Session *s, size_t &n) { n = s->samples * 2; return s->stereo; }
static std::vector<uint8_t> snapshot(Session *s) { return state(s); }
#elif defined(RUN_AHEAD_GBA)
static constexpr const char *PLATFORM = "GBA";
static const int16_t *sound(Session *s, size_t &n) { n = s->samples.size(); return s->samples.data(); }
static std::vector<uint8_t> snapshot(Session *s) {
  std::vector<uint8_t> b(s->core->stateSize(s->core));
  s->core->saveState(s->core, b.data());
  return b;
}
#elif defined(RUN_AHEAD_VB)
#include "test_rom.h"
static constexpr const char *PLATFORM = "VB";
static const int16_t *sound(Session *s, size_t &n) { n = s->samples.size(); return s->samples.data(); }
static std::vector<uint8_t> snapshot(Session *) {
  std::vector<uint8_t> b;
  vb::saveState(b);
  return b;
}
#else
static constexpr const char *PLATFORM = nullptr;
static const int16_t *sound(Session *s, size_t &n) { n = s->samples.size(); return s->samples.data(); }
static std::vector<uint8_t> snapshot(Session *s) {
  std::vector<uint8_t> b(GB_get_save_state_size(s->gb));
  GB_save_state_to_buffer(s->gb, b.data());
  return b;
}
#endif
#if defined(RUN_AHEAD_VB)
#define CALL(name) Java_com_sbro_emucored_core_vb_EcdVbSessionEngine_##name
#else
#define CALL(name) JNI(name)
#endif
struct Run {
  std::vector<std::vector<uint32_t>> pictures;
  std::vector<int16_t> pcm;
  std::vector<std::vector<uint8_t>> states;
  double ms = 0;
};
static constexpr int FRAMES = 2400;
static bool held(int frame) { return frame > 300 && frame % 90 < 6; }
static std::vector<std::string> chosen;
static bool play(const std::string &game, const std::string &dir, const char *ahead, Run &run) {
  const std::string battery = dir + "/run-ahead.sav";
  remove(battery.c_str());
#if defined(RUN_AHEAD_VB)
  // "flag" and the like: a game of our own.
  const auto rom = romByName(game);
  const std::string file = dir + "/run-ahead.vb";
  Launch launch{file, battery, "game", ""};
  launch.audio = false;
  Session *s = writeBytes(file, rom.data(), rom.size()) ? createSession(launch) : nullptr;
  remove(file.c_str());
#else
  const bool colour = game.size() > 4 && game.substr(game.size() - 4) == ".gbc";
  Session *s = createSession(game, battery, PLATFORM ? PLATFORM : colour ? "GBC" : "GB", false);
#endif
  if (!s) return puts("no session"), false;
#if defined(RUN_AHEAD_VB)
  for (const auto &o : chosen)
    if (!sessionOption(s, o.substr(0, o.find('=')), o.substr(o.find('=') + 1))) return false;
#endif
  if ( !s->runAhead.setOption("run_ahead_frames", ahead)) return false;
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < FRAMES; i++) {
    CALL(nativeButton)(nullptr, nullptr, (jlong)s, 0, i / 90 % 2 ? 4 : 0, held(i));
    if (!CALL(nativeFrame)(nullptr, nullptr, (jlong)s)) return false;
    size_t n = 0;
    const int16_t *pcm = sound(s, n);
    run.pcm.insert(run.pcm.end(), pcm, pcm + n);
#if defined(RUN_AHEAD_VB)
    run.pictures.emplace_back(s->pixels, s->pixels + s->picture.width() * s->picture.height());
#else
    run.pictures.push_back(s->pixels);
#endif
    if (i % 200 == 199) run.states.push_back(snapshot(s));
  }
  run.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / FRAMES;
#if defined(RUN_AHEAD_VB)
  destroySession(s);
#else
  delete s;
#endif
  return true;
}
int main(int argc, char **argv) {
  if (argc < 3) return 2;
  chosen.assign(argv + 3, argv + argc);
#if !defined(RUN_AHEAD_NES) && !defined(RUN_AHEAD_GBA) && !defined(RUN_AHEAD_VB)
  GB_random_set_enabled(false);
#endif
  Run plain;
  if (!play(argv[1], argv[2], "OFF", plain)) return puts("FAIL cannot play"), 1;
  bool ok = true;
  for (const char *ahead : {"1", "3"}) {
    Run run;
    if (!play(argv[1], argv[2], ahead, run)) return puts("FAIL cannot play ahead"), 1;
    const int n = ahead[0] - '0';
    int same = 0, checked = 0, states = 0;
    // The Virtual Boy's colours by layer are smoothed with the picture before, which the very first one does not have.
    constexpr bool vb = PLATFORM && PLATFORM[0] == 'V';
    for (int i = vb ? 1 : 0; i + n < FRAMES; i++) {
      bool steady = true;
      for (int k = 1; k <= n; k++) steady = steady && held(i) == held(i + k);
      if (steady) {
        const auto &a = run.pictures[i], &b = plain.pictures[i + n];
        checked++, same += a == b;
        if (a != b && getenv("VERBOSE")) {
          size_t pixels = 0;
          for (size_t k = 0; k < std::min(a.size(), b.size()); k++) pixels += a[k] != b[k];
          printf("  picture %d: %zu pixels differ\n", i, pixels);
        }
      }
    }
    for (size_t i = 0; i < run.states.size(); i++) {
      int bytes = 0, first = -1;
      const auto &a = run.states[i], &b = plain.states[i];
      for (size_t k = 0; k < std::min(a.size(), b.size()); k++)
        if (a[k] != b[k] && bytes++ == 0) first = static_cast<int>(k);
      states += a == b;
      if (a != b && getenv("VERBOSE")) printf("  state %zu: %d of %zu bytes differ, first at %d\n", i, bytes, b.size(), first);
    }
    const size_t samples = std::min(run.pcm.size(), plain.pcm.size());
    double error = 0, power = 0;
    int worst = 0;
    for (size_t i = 0; i < samples; i++) {
      const int d = run.pcm[i] - plain.pcm[i];
      error += double(d) * d, power += double(plain.pcm[i]) * plain.pcm[i];
      worst = std::max(worst, std::abs(d));
    }
    printf("ahead %s: pictures %d/%d, states %d/%zu, sound %zu vs %zu samples, rms error %.2f of %.2f, worst %d, "
           "%.2f ms per frame (plain %.2f)\n", ahead, same, checked, states, run.states.size(), run.pcm.size(),
           plain.pcm.size(), std::sqrt(error / samples), std::sqrt(power / samples), worst, run.ms, plain.ms);
    ok = ok && same == checked && run.pcm.size() == plain.pcm.size() && worst == 0;
    if (vb) ok = ok && states == static_cast<int>(run.states.size());
  }
  puts(ok ? "PASS" : "DIFFERS");
  return ok ? 0 : 1;
}
