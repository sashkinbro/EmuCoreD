// SPDX-License-Identifier: GPL-3.0-or-later
// Checks of the core for the device's shell, see README.md. Never part of the app.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "assembler.h"
#include "colour/tile_tags.h"
#include "colours.h"
#include "machine/machine.h"
#include "picture.h"
#include "programs.h"
#include "test_rom.h"
#include "watched.h"

namespace {
std::map<std::string, std::string> options;
std::string option(const std::string &key, const std::string &otherwise) {
  const auto found = options.find(key);
  return found == options.end() ? otherwise : found->second;
}
int number(const std::string &key, int otherwise) { return std::atoi(option(key, std::to_string(otherwise)).c_str()); }

uint64_t fnv(uint64_t hash, const void *data, size_t size) {
  const auto *bytes = static_cast<const uint8_t *>(data);
  for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 0x100000001B3ull;
  return hash;
}
constexpr uint64_t kFnv = 0xCBF29CE484222325ull;
/** The same for much: eight bytes at a time. */
uint64_t fnv64(const void *data, size_t size) {
  const auto *words = static_cast<const uint64_t *>(data);
  uint64_t hash = kFnv;
  for (size_t i = 0; i < size / 8; ++i) hash = (hash ^ words[i]) * 0x100000001B3ull, hash ^= hash >> 31;
  return hash;
}

std::vector<uint32_t> raw(vb::kWidth *vb::kHeight);
std::vector<int16_t> sound(2 * 4096);

/** The buttons of a frame: always the same ones, held for a while. */
uint16_t buttonsOf(int frame) {
  v810::Random random(frame / 7 + 5);
  return static_cast<uint16_t>(random.next() & random.next() & 0x3FFF);
}
struct Frame {
  uint64_t picture = 0, sound = 0;
  bool operator==(const Frame &o) const { return picture == o.picture && sound == o.sound; }
};
Frame step(int frame, bool looked = true) {
  vb::setButtons(buttonsOf(frame));
  const int n = vb::runFrame(looked ? raw.data() : nullptr, sound.data(), 4096);
  Frame f;
  f.sound = fnv(kFnv, sound.data(), n * 4);
  if (!looked) return f;
  // The brightness alone: what a plain red picture is made of.
  std::vector<uint8_t> grey(raw.size());
  for (size_t i = 0; i < raw.size(); ++i) grey[i] = static_cast<uint8_t>(raw[i]);
  f.picture = fnv(kFnv, grey.data(), grey.size());
  return f;
}
uint64_t stateHash(bool comparable = false) {
  std::vector<uint8_t> state;
  vb::saveState(state);
  if (const std::string to = option("state", ""); !to.empty()) std::ofstream(to, std::ios::binary).write(reinterpret_cast<const char *>(state.data()), static_cast<std::streamsize>(state.size()));
  if (comparable) { // How far the next event is depends on how often the chips ask for one, and is found again after loading.
    static constexpr std::string_view kNext = "next_event_ts_delta";
    const auto at = std::search(state.begin(), state.end(), kNext.begin(), kNext.end());
    if (state.end() - at > 32) std::fill_n(at + kNext.size(), 9, uint8_t{0});
  }
  return fnv(kFnv, state.data(), state.size());
}
bool start(const std::string &name) {
  const auto rom = romByName(name);
  if (vb::load(rom.data(), rom.size())) return true;
  printf("%s: not a game\n", name.c_str());
  return false;
}
struct Played {
  uint64_t pictures = kFnv, sounds = kFnv, state = 0;
  bool operator==(const Played &o) const { return pictures == o.pictures && sounds == o.sounds && state == o.state; }
};
void add(Played &p, const Frame &f) {
  p.pictures = fnv(p.pictures, &f.picture, 8);
  p.sounds = fnv(p.sounds, &f.sound, 8);
}
Played play(const std::string &name, int frames) {
  Played p;
  if (!start(name)) return p;
  for (int i = 0; i < frames; ++i) add(p, step(i));
  p.state = stateHash();
  return p;
}

/** How much code the recompiler makes of a game. */
void ratio(const std::string &name, int frames) {
  vb::setProcessor(makeCounting);
  if (!start(name)) return;
  const int skip = number("skip", 0);
  Work before;
  for (int i = 0; i < skip + frames; ++i) {
    if (i == skip) before = workDone();
    if (i == skip && number("top", 0)) showHottest(0, {});
    step(i);
  }
  const Work after = workDone();
  const double guest = after.guest - before.guest, host = after.host - before.host, interpreted = after.interpreted - before.interpreted;
  printf("%-8s per frame: %.0f instructions, %.1f%% of them interpreted, %.0f blocks of %.1f; %.2f host instructions for each one\n", name.c_str(),
         (guest + interpreted) / frames, interpreted / (guest + interpreted) * 100, (after.blocks - before.blocks) / double(frames), guest / (after.blocks - before.blocks), host / guest);
  if (number("top", 0)) showHottest(static_cast<size_t>(number("top", 0)), romByName(name));
  vb::setProcessor(vb::createRecompiler);
}

/** Whole games in both processors: picture, sound, save state and every event, frame by frame. Then the save states of
 *  each are played on in the other. */
int both(const std::string &name, int frames) {
  struct Seen { Frame frame; uint64_t state, events; };
  struct Saved { int frame; std::vector<uint8_t> state; vb::SoundTail tail; };
  std::vector<Seen> first;
  std::vector<Saved> saved[2];
  const int every = std::max(1, frames / 12), after = std::min(24, every);
  int failures = 0;
  for (const auto make : {makeWatchedInterpreter, makeWatchedRecompiler}) {
    vb::setProcessor(make);
    auto &mine = saved[make == makeWatchedRecompiler];
    if (!start(name)) { failures = 1; break; }
    seenAtEvents = 0;
    for (int i = 0; i < frames && !failures; ++i) {
      if (i % every == every / 2) {
        Saved &s = mine.emplace_back();
        s.frame = i;
        vb::saveState(s.state);
        vb::saveSound(s.tail);
      }
      const Frame f = step(i);
      const Seen now{f, i % 8 ? 0 : stateHash(), seenAtEvents};
      if (make == makeWatchedInterpreter) {
        first.push_back(now);
        continue;
      }
      const Seen &was = first[i];
      const char *what = now.events != was.events ? "events" : !(now.frame == was.frame) ? "picture or sound" : now.state != was.state ? "state" : nullptr;
      if (what) printf("  FAIL %s: frame %d: other %s\n", name.c_str(), i, what), ++failures;
    }
  }
  for (const auto make : {makeWatchedInterpreter, makeWatchedRecompiler}) {
    if (failures) break;
    vb::setProcessor(make);
    if (!start(name)) return 1;
    for (const Saved &s : saved[make == makeWatchedInterpreter]) {
      bool same = vb::loadState(s.state.data(), s.state.size());
      vb::loadSound(s.tail);
      for (int i = s.frame; same && i < std::min(frames, s.frame + after); ++i) {
        same = step(i) == first[i].frame && (i % 8 || stateHash() == first[i].state);
        if (!same) printf("  FAIL %s: frame %d differs, from the other processor's state of frame %d\n", name.c_str(), i, s.frame);
      }
      failures += !same;
    }
  }
  vb::setProcessor(vb::createRecompiler);
  printf("%-8s %d frames in both processors%s\n", name.c_str(), frames, failures ? "" : ", ok");
  return failures;
}

#define CHECK(what, ...)                  \
  do {                                    \
    if (!(what)) {                        \
      printf("  FAIL %s: ", name.c_str()); \
      printf(__VA_ARGS__);                \
      puts("");                           \
      ++failures;                         \
    }                                     \
  } while (0)

/** One game: the same twice, the same from a save state (here and in a new console), the same when nobody looks, and
 *  whatever the colours are. */
int checkRom(const std::string &name, int frames) {
  int failures = 0;
  const Played first = play(name, frames);
  if (!first.state) return 1;
  CHECK(play(name, frames) == first, "a second run differs");

  if (!start(name)) return 1;
  std::vector<Frame> seen;
  std::vector<std::vector<uint8_t>> states;
  std::vector<vb::SoundTail> tails;
  const int every = std::max(1, frames / 24), after = every + 9;
  for (int i = 0; i < frames; ++i) {
    if (i % every == 0) {
      vb::saveState(states.emplace_back());
      vb::saveSound(tails.emplace_back());
    }
    seen.push_back(step(i));
  }
  const auto replay = [&](const char *where, bool tail) {
    for (size_t s = 0; s < states.size(); ++s) {
      if (!vb::loadState(states[s].data(), states[s].size())) {
        CHECK(false, "a state was refused %s", where);
        return;
      }
      if (tail) vb::loadSound(tails[s]);
      std::vector<uint8_t> again;
      vb::saveState(again);
      if (again != states[s]) {
        // The names in a state stand before the values.
        const size_t at = std::mismatch(again.begin(), again.end(), states[s].begin()).first - again.begin();
        std::string before;
        for (size_t i = at < 60 ? 0 : at - 60; i < at; ++i) before += states[s][i] > 32 && states[s][i] < 127 ? static_cast<char>(states[s][i]) : '.';
        CHECK(false, "state %zu is another after loading %s, at %zu: %02X, was %02X, after \"%s\"", s, where, at, again[at], states[s][at], before.c_str());
      }
      const int from = static_cast<int>(s) * every;
      for (int i = from; i < std::min(frames, from + after); ++i) {
        const Frame f = step(i);
        // The first picture after loading is one the console began to show before.
        CHECK(f.picture == seen[i].picture, "picture %d differs %d after a state %s", i, i - from, where);
        if (tail) CHECK(f.sound == seen[i].sound, "sound of frame %d differs %d after a state %s", i, i - from, where);
        if (failures > 10) return;
      }
    }
  };
  replay("in the same game", true);
  if (start(name)) replay("in a new one", false);

  // Nobody looks at two frames of three.
  if (start(name))
    for (int i = 0; i < frames; ++i) {
      const bool looked = i % 3 == 0;
      const Frame f = step(i, looked);
      CHECK(f.sound == seen[i].sound && (!looked || f.picture == seen[i].picture), "frame %d differs when others are not drawn", i);
      if (failures > 10) return failures;
    }
  CHECK(stateHash() == first.state, "the game goes another way when nobody looks");

  // Colours are painted beside the game: brightness, sound and state stay, whatever is chosen.
  const auto rom = romByName(name);
  Picture picture;
  picture.setGame(Picture::Game::of(rom, "test"), {}, [](const std::string &) { return std::vector<uint8_t>(); });
  if (start(name)) {
    static constexpr const char *kModes[] = {"auto", "multicolor", "gradient", "tint"};
    static constexpr const char *kViews[] = {"side_by_side", "left", "right", "red_cyan", "top_bottom"};
    for (int i = 0; i < frames; ++i) {
      if (i % 5 == 0) picture.setOption("colour_mode", kModes[i / 5 % 4]);
      if (i % 7 == 0) picture.setOption("view_mode", kViews[i / 7 % 5]);
      const Frame f = step(i);
      picture.draw();
      CHECK(f == seen[i], "frame %d differs with colours", i);
      if (failures > 10) return failures;
    }
    CHECK(stateHash() == first.state, "the game goes another way with colours");
  }
  // Without colours the picture is the brightness in one colour.
  picture.setOption("colour_mode", "tint");
  picture.setOption("colour_tint", "white");
  picture.setOption("view_mode", "side_by_side");
  const uint32_t *plain = picture.draw();
  size_t wrong = 0;
  for (size_t i = 0; i < raw.size(); ++i) wrong += (plain[i] & 0xFFFFFF) != (raw[i] & 0xFF) * 0x010101u;
  CHECK(!wrong, "%zu pixels are not plain without colours", wrong);
  printf("%-8s %d frames: pictures %016llx sound %016llx state %016llx%s\n", name.c_str(), frames, (unsigned long long)first.pictures,
         (unsigned long long)first.sounds, (unsigned long long)first.state, failures ? "" : ", ok");
  return failures;
}

/** 600 frames of our own games. Written down when each frame was equal to that of the plain core we started from, except
 *  in "halt": there HALT stops at once, which it did not do before. */
struct Golden { const char *name; uint64_t pictures, sounds, state; };
constexpr Golden kGolden[] = {
#include "golden.inc"
};
constexpr uint64_t kFpuHash = 0x3023574636dfe7ebull; // softfloat 2b gives this

int checkGolden() {
  int failures = 0;
  for (const Golden &g : kGolden) {
    const Played p = play(g.name, 600);
    const uint64_t state = stateHash(true);
    const bool ok = p.pictures == g.pictures && p.sounds == g.sounds && state == g.state;
    printf("{\"%s\", 0x%016llxull, 0x%016llxull, 0x%016llxull}, // %s\n", g.name, (unsigned long long)p.pictures, (unsigned long long)p.sounds, (unsigned long long)state, ok ? "ok" : "FAIL");
    failures += !ok;
  }
  return failures;
}

/** The coloured pictures of our games, written down when a pixel was coloured on its own, one after the other. */
struct Painted { const char *game, *setup; uint64_t pictures; };
constexpr Painted kPainted[] = {
#include "painted.inc"
};
struct Look { const char *mode, *view; bool pack; };
constexpr Look kLooks[] = {{"auto", "left", false}, {"auto", "right", false}, {"auto", "side_by_side", false}, {"auto", "red_cyan", false},
                           {"multicolor", "left", false}, {"multicolor", "cross_eyed", false}, {"gradient", "right", false}, {"gradient", "top_bottom", false},
                           {"tint", "left", false}, {"tint", "amber_blue", false}, {"auto", "left", true}, {"auto", "right", true},
                           {"auto", "side_by_side", true}, {"multicolor", "side_by_side", true}, {"changing", "", false}, {"changing", "", true}};
std::vector<uint8_t> inventPack(const std::string &name, int frames) {
  if (!start(name)) return {};
  Picture picture; // (the game before took the tags with it when it ended)
  picture.setGame({}, {}, [](const std::string &) { return std::vector<uint8_t>(); });
  picture.setOption("colour_mode", "auto");
  tile_tags_set_detail(TILE_TAGS_FULL);
  Drawn drawn;
  for (int i = 0; i < frames; ++i) {
    step(i);
    if (i % 10 == 0) drawn.look();
  }
  return drawn.pack();
}
int checkColours(const std::string &name, int frames) {
  const std::vector<uint8_t> pack = inventPack(name, frames);
  const bool tiles = pack.size() > 1000;
  if (!tiles) printf("%s draws no tiles: no colour pack for it\n", name.c_str());
  const int each = number("each", 0);
  int failures = 0;
  for (const Look &look : kLooks) {
    const std::string setup = std::string(look.mode) + (*look.view ? " " : "") + look.view + (look.pack ? " pack" : "");
    if ((look.pack && !tiles) || (!option("setup", "").empty() && setup != option("setup", ""))) continue;
    if (!start(name)) return 1;
    Picture picture;
    picture.setGame({}, look.pack ? pack : std::vector<uint8_t>(), [](const std::string &) { return std::vector<uint8_t>(); });
    const bool changing = !*look.view;
    if (!changing) picture.setOption("colour_mode", look.mode), picture.setOption("view_mode", look.view);
    uint64_t hash = kFnv;
    std::vector<uint8_t> state;
    for (int i = 0; i < frames; ++i) {
      if (changing && i % 40 == 0) {
        static constexpr const char *kModes[] = {"auto", "gradient", "auto", "multicolor", "tint"}, *kViews[] = {"left", "red_cyan", "right", "side_by_side"};
        picture.setOption("colour_mode", kModes[i / 40 % 5]);
        picture.setOption("view_mode", kViews[i / 40 % 4]);
      }
      if (changing && i % 90 == 20) vb::saveState(state);
      if (changing && i % 90 == 50) vb::loadState(state.data(), state.size());
      const bool looked = !changing || i % 11 != 3;
      step(i, looked);
      if (!looked) continue;
      const uint32_t *pixels = picture.draw();
      const uint64_t one = fnv64(pixels, static_cast<size_t>(picture.width()) * picture.height() * 4);
      hash = fnv(hash, &one, 8);
      if (each) printf("%s %s %d %016llx\n", name.c_str(), setup.c_str(), i, (unsigned long long)one);
    }
    const Painted *known = nullptr;
    for (const Painted &p : kPainted)
      if (name == p.game && setup == p.setup && frames == 300) known = &p;
    const bool ok = !known || known->pictures == hash;
    printf("{\"%s\", \"%s\", 0x%016llxull},%s\n", name.c_str(), setup.c_str(), (unsigned long long)hash, !known ? "" : ok ? " // ok" : " // FAIL");
    failures += !ok;
  }
  return failures;
}

double seconds(clockid_t which) {
  timespec t{};
  clock_gettime(which, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
/** What a frame costs, one part of the work after the other. */
void bench(const std::string &name, int frames) {
  const auto rom = romByName(name);
  const std::string packPath = option("pack", "");
  std::vector<uint8_t> pack;
  if (!packPath.empty()) {
    std::ifstream file(packPath, std::ios::binary);
    pack.assign(std::istreambuf_iterator<char>(file), {});
  }
  struct Setup { const char *what, *mode, *view; };
  static constexpr Setup kSetups[] = {{"processor, sound, drawing", nullptr, nullptr}, {"+ picture of both eyes", "", nullptr},
                                      {"+ one colour, one eye", "tint", "left"}, {"+ gradient, one eye", "gradient", "left"},
                                      {"+ four colours, one eye", "multicolor", "left"}, {"+ by layers, one eye", "auto", "left"},
                                      {"+ by layers, both eyes", "auto", "side_by_side"}, {"+ by layers, red/cyan", "auto", "red_cyan"}};
  printf("%s, %d frames%s\n", name.c_str(), frames, pack.empty() ? "" : ", with a colour pack");
  for (const Setup &setup : kSetups) {
    if (!option("setup", "").empty() && (setup.view ? std::string(setup.mode) + " " + setup.view : "core") != option("setup", "")) continue;
    if (!start(name)) return;
    Picture picture;
    picture.setGame(Picture::Game::of(rom, "test"), pack, [](const std::string &) { return std::vector<uint8_t>(); });
    const bool painted = setup.mode && *setup.mode;
    if (painted) {
      picture.setOption("colour_mode", setup.mode);
      picture.setOption("view_mode", setup.view);
    } else {
      picture.setOption("colour_mode", "tint");
    }
    const auto frame = [&](int i) {
      vb::setButtons(buttonsOf(i));
      vb::runFrame(setup.mode && !painted ? raw.data() : nullptr, sound.data(), 4096);
      if (painted) picture.draw();
    };
    const int skip = std::max(64, number("skip", 64));
    for (int i = 0; i < skip; ++i) frame(i);
    std::vector<double> times;
    const double cpu = seconds(CLOCK_PROCESS_CPUTIME_ID);
    double last = seconds(CLOCK_MONOTONIC);
    for (int i = skip; i < skip + frames; ++i) {
      frame(i);
      const double now = seconds(CLOCK_MONOTONIC);
      times.push_back((now - last) * 1000);
      last = now;
    }
    const double used = (seconds(CLOCK_PROCESS_CPUTIME_ID) - cpu) * 1000 / frames;
    double sum = 0;
    for (const double t : times) sum += t;
    std::sort(times.begin(), times.end());
    printf("  %-28s %.3f ms per frame, slowest of a hundred %.3f, processor time %.3f\n", setup.what, sum / frames, times[frames * 99 / 100], used);
  }
}
/** At the console's own speed, asleep between the frames: what the battery pays. */
void load(const std::string &name, int secondsLong) {
  const auto rom = romByName(name);
  for (const char *mode : {"tint", "auto"}) {
    if (!start(name)) return;
    Picture picture;
    picture.setGame(Picture::Game::of(rom, "test"), {}, [](const std::string &) { return std::vector<uint8_t>(); });
    picture.setOption("colour_mode", mode);
    const int frames = static_cast<int>(secondsLong * vb::kFrameRate);
    const int skip = number("skip", 0);
    for (int i = 0; i < skip; ++i) step(i);
    const double begin = seconds(CLOCK_MONOTONIC), cpu = seconds(CLOCK_PROCESS_CPUTIME_ID);
    for (int i = 0; i < frames; ++i) {
      vb::setButtons(buttonsOf(skip + i));
      vb::runFrame(nullptr, sound.data(), 4096);
      picture.draw();
      const double due = begin + (i + 1) / vb::kFrameRate;
      timespec until{static_cast<time_t>(due), static_cast<long>((due - static_cast<time_t>(due)) * 1e9)};
      clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, nullptr);
    }
    const double wall = seconds(CLOCK_MONOTONIC) - begin, used = seconds(CLOCK_PROCESS_CPUTIME_ID) - cpu;
    printf("%s, %s, %d s at normal speed: %.1f%% of a core, %.3f ms of processor time per frame\n", name.c_str(), mode, secondsLong, used / wall * 100, used * 1000 / frames);
  }
}
/** A line for each frame, to compare with another core. */
void list(const std::string &name, int frames) {
  if (!start(name)) return;
  for (int i = 0; i < frames; ++i) {
    vb::setButtons(buttonsOf(i));
    const int n = vb::runFrame(raw.data(), sound.data(), 4096);
    std::vector<uint8_t> grey(raw.size());
    for (size_t k = 0; k < raw.size(); ++k) grey[k] = static_cast<uint8_t>(raw[k]);
    printf("%d %016llx %016llx %d\n", i, (unsigned long long)fnv(kFnv, grey.data(), grey.size()), (unsigned long long)fnv(kFnv, sound.data(), n * 4), n);
  }
}
/** A picture as the app shows it, as a PPM file. */
int shot(const std::string &name, int frame, const std::string &path) {
  if (!start(name)) return 1;
  const auto rom = romByName(name);
  Picture picture;
  picture.setGame(Picture::Game::of(rom, "test"), {}, [](const std::string &) { return std::vector<uint8_t>(); });
  for (const char *key : {"colour_mode", "colour_palette", "colour_gradient", "colour_tint", "view_mode"})
    if (options.count(key) && !picture.setOption(key, options[key])) return printf("unknown %s\n", key), 1;
  const uint32_t *pixels = nullptr;
  for (int i = 0; i <= frame; ++i) {
    step(i);
    pixels = picture.draw();
  }
  std::ofstream file(path, std::ios::binary);
  file << "P6 " << picture.width() << ' ' << picture.height() << " 255\n";
  for (int i = 0; i < picture.width() * picture.height(); ++i) {
    const char rgb[] = {static_cast<char>(pixels[i] >> 16), static_cast<char>(pixels[i] >> 8), static_cast<char>(pixels[i])};
    file.write(rgb, 3);
  }
  return file ? 0 : 1;
}
} // namespace

int main(int argc, char **argv) {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  std::vector<std::string> words;
  for (int i = 1; i < argc; ++i) {
    const std::string word = argv[i];
    const size_t equal = word.find('=');
    if (equal == std::string::npos) words.push_back(word);
    else options[word.substr(0, equal)] = word.substr(equal + 1);
  }
  if (option("processor", "") == "interpreter") vb::setProcessor(vb::createInterpreter);
  const std::string suite = words.empty() ? "all" : words[0];
  std::vector<std::string> games(words.begin() + std::min<size_t>(words.size(), 1), words.end());
  if (games.empty() && suite == "colours") games = {"still", "quiet", "layers", "pairs", "flag", "halt", "poll", "noise1"};
  if (games.empty()) games = {"poll", "flag", "halt", "still", "quiet", "layers", "pairs", "noise1", "noise2", "noise3", "noise4"};
  int failures = 0;

  if (suite == "bench") for (const auto &g : games) bench(g, number("frames", 1500));
  else if (suite == "load") for (const auto &g : games) load(g, number("seconds", 10));
  else if (suite == "list") for (const auto &g : games) list(g, number("frames", 600));
  else if (suite == "ratio") for (const auto &g : games) ratio(g, number("frames", 600));
  else if (suite == "rom") {
    std::ofstream file(option("to", "game.vb"), std::ios::binary);
    const auto rom = romByName(games[0]);
    file.write(reinterpret_cast<const char *>(rom.data()), static_cast<std::streamsize>(rom.size()));
  } else if (suite == "shot") return shot(games[0], number("frame", 100), option("to", "shot.ppm"));
  else if (suite != "all" && suite != "cpu" && suite != "games" && suite != "golden" && suite != "fpu" && suite != "both" && suite != "colours") return puts("see README.md"), 2;

  if (suite == "all" || suite == "fpu") {
    const uint64_t hash = fpuHash();
    printf("floating point 0x%016llx %s\n", (unsigned long long)hash, hash == kFpuHash ? "ok" : "FAIL");
    failures += hash != kFpuHash;
  }
  if (suite == "all" || suite == "cpu") {
    ProgramOptions p;
    p.only = option("only", "");
    p.count = number("count", static_cast<int>(p.count));
    p.seed = number("seed", static_cast<int>(p.seed));
    p.examples = number("examples", static_cast<int>(p.examples));
    if (option("self", "").empty()) failures += comparePrograms(vb::createInterpreter, vb::createRecompiler, p);
    else failures += comparePrograms(vb::createInterpreter, vb::createInterpreter, p);
  }
  if (suite == "all" || suite == "cpu") failures += checkReplacedCode();
  if (suite == "all" || suite == "golden") failures += checkGolden();
  if (suite == "all" || suite == "both")
    for (const auto &g : games) failures += both(g, number("frames", 600));
  if (suite == "all" || suite == "colours")
    for (const auto &g : games)
      if (suite == "colours" || g.rfind("noise", 0) != 0 || g == "noise1") failures += checkColours(g, number("frames", 300));
  if (suite == "all" || suite == "games")
    for (const auto &g : games) failures += checkRom(g, number("frames", 600));
  if (suite == "all" || suite == "cpu" || suite == "games" || suite == "golden" || suite == "fpu" || suite == "both" || suite == "colours") puts(failures ? "FAILED" : "PASS");
  return failures ? 1 : 0;
}
