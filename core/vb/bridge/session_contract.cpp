// SPDX-License-Identifier: GPL-3.0-or-later
// The bridge without the app: saves, states, cheats, buttons, options, colour packs.
// Arguments: a writable folder, and the folder of the colour packs to check these too.
// <folder> load <game> [skip]: only how busy all threads are in play, with the interpreter and with the recompiler.
#include "session.cpp"
#include "../ecd/src/cpu/cpu.h"
#include "../oracle/test_rom.h"
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <iterator>
#include <map>
#define JNI_CALL(name) Java_com_sbro_emucored_core_vb_EcdVbSessionEngine_##name
#define CHECK(...)                                    \
  do {                                              \
    if (!(__VA_ARGS__)) {                                     \
      fprintf(stderr, "FAIL %d: %s\n", __LINE__, #__VA_ARGS__); \
      return 1;                                     \
    }                                               \
  } while (0)

static bool frames(Session *s, int count) {
  for (int i = 0; i < count; ++i)
    if (!JNI_CALL(nativeFrame)(nullptr, nullptr, reinterpret_cast<jlong>(s))) return false;
  return true;
}
static uint16_t buttonsAfter(Session *s, int button, bool pressed) {
  JNI_CALL(nativeButton)(nullptr, nullptr, reinterpret_cast<jlong>(s), 0, button, pressed);
  return s->pad;
}
static bool isAside(const std::string &dir, const std::string &prefix) {
  bool found = false;
  DIR *d = opendir(dir.c_str());
  while (dirent *entry = d ? readdir(d) : nullptr)
    if (std::string(entry->d_name).rfind(prefix, 0) == 0) found = true, unlink((dir + "/" + entry->d_name).c_str());
  if (d) closedir(d);
  return found;
}
/** Seconds of processor time of every thread so far, by name. */
static std::map<std::string, double> threadTimes() {
  std::map<std::string, double> times;
  DIR *d = opendir("/proc/self/task");
  while (dirent *entry = d ? readdir(d) : nullptr) {
    const std::string task = std::string("/proc/self/task/") + entry->d_name;
    std::string name;
    double ns = 0;
    if (entry->d_name[0] == '.' || !std::getline(std::ifstream(task + "/comm"), name) || !(std::ifstream(task + "/schedstat") >> ns)) continue;
    times[std::to_string(getpid()) == entry->d_name ? "game" : name] += ns / 1e9;
  }
  if (d) closedir(d);
  return times;
}
/** Buttons as if somebody played. */
static uint16_t played(int frame) {
  uint32_t r = (static_cast<uint32_t>(frame) / 7 + 5) * 0x9E3779B1u;
  r ^= r >> 15;
  return static_cast<uint16_t>(r & r >> 13 & 0x3FFF);
}
/** The console with its sound running, at its own speed: how busy all threads are together. skip: frames before. */
static int load(const Launch &launch, int skip = 0) {
  Launch with = launch;
  with.audio = true;
  Session *s = createSession(with);
  CHECK(s);
  std::vector<int16_t> unheard(2 * 4096);
  for (int i = 0; i < skip; ++i) {
    vb::setButtons(played(i));
    vb::runFrame(nullptr, unheard.data(), 4096);
  }
  // The stream may open later than the session: without it there is no sound thread to measure.
  for (int i = 0; i < 200 && !s->output.audioRead.load(); ++i) {
    CHECK(frames(s, 1));
    const timespec frame{0, static_cast<long>(1e9 / vb::kFrameRate)};
    nanosleep(&frame, nullptr);
  }
  CHECK(s->output.audioRead.load() > 0);
  timespec from{}, until{}, cpu[2]{};
  clock_gettime(CLOCK_MONOTONIC, &from);
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu[0]);
  constexpr int kFrames = 500;
  const auto before = threadTimes();
  for (int i = 1; i <= kFrames; ++i) {
    if (skip) s->pad = played(skip + i);
    CHECK(frames(s, 1));
    const auto ns = static_cast<int64_t>(from.tv_nsec + i * 1e9 / vb::kFrameRate);
    until = {from.tv_sec + static_cast<time_t>(ns / 1000000000), static_cast<long>(ns % 1000000000)};
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, nullptr);
  }
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu[1]);
  const double used = cpu[1].tv_sec - cpu[0].tv_sec + (cpu[1].tv_nsec - cpu[0].tv_nsec) / 1e9;
  printf("all threads with sound: %.1f%% of a core at normal speed, %.3f ms per frame (%s)\n", used / (kFrames / vb::kFrameRate) * 100, used * 1000 / kFrames, vb::processorName());
  for (const auto &[name, seconds] : threadTimes())
    if (const double ms = (seconds - (before.count(name) ? before.at(name) : 0)) * 1000 / kFrames; ms >= 0.005) printf("  %-16s %.3f\n", name.c_str(), ms);
  destroySession(s);
  return 0;
}

int main(int argc, char **argv) {
  CHECK(argc >= 2);
  if (argc > 3 && !strcmp(argv[2], "load")) {
    Launch real;
    real.path = argv[3];
    real.battery = std::string(argv[1]) + "/load.sav";
    real.name = "load";
    for (const auto make : {vb::createInterpreter, vb::createRecompiler}) {
      vb::setProcessor(make);
      CHECK(load(real, argc > 4 ? std::atoi(argv[4]) : 2900) == 0);
      unlink(real.battery.c_str());
    }
    return 0;
  }
  const std::string dir = argv[1], game = dir + "/test.vb", battery = dir + "/test.sav", state = dir + "/test.state";
  const auto rom = testRom(Wait::Flag);
  CHECK(writeBytes(game, rom.data(), rom.size()));
  unlink(battery.c_str());
  Launch launch;
  launch.path = game;
  launch.battery = battery;
  launch.name = "test";
  launch.audio = false;

  // What is not a game of this console does not start.
  CHECK(!createSession({dir + "/nothing.vb", battery, "nothing"}));
  CHECK(writeBytes(dir + "/odd.vb", rom.data(), rom.size() - 1));
  Launch odd = launch;
  odd.path = dir + "/odd.vb";
  CHECK(!createSession(odd));

  Session *s = createSession(launch);
  CHECK(s && !createSession(launch));
  const auto handle = reinterpret_cast<jlong>(s);
  size_t sound = 0;
  for (int i = 0; i < 50; ++i) {
    CHECK(frames(s, 1));
    sound += s->samples.size() / 2;
  }
  CHECK(std::llabs(static_cast<long long>(sound) - static_cast<long long>(50 * vb::kSampleRate / vb::kFrameRate)) < 100);
  CHECK(std::any_of(s->pixels, s->pixels + 384 * 224, [](uint32_t p) { return (p & 0xFFFFFF) != 0; }));

  // Buttons: both pads, no opposite ways, the sticks as pads.
  CHECK(buttonsAfter(s, 0, true) == vb::kA && buttonsAfter(s, 0, false) == 0);
  static constexpr struct { int button; uint16_t bit; } kButtons[] = {
      {1, vb::kB}, {4, vb::kStart}, {5, vb::kSelect}, {6, vb::kL}, {7, vb::kR}, {10, vb::kLeftUp}, {11, vb::kLeftDown}, {12, vb::kLeftLeft},
      {13, vb::kLeftRight}, {34, vb::kRightUp}, {35, vb::kRightDown}, {36, vb::kRightLeft}, {37, vb::kRightRight}, {2, 0}, {33, 0}, {99, 0}};
  for (const auto &b : kButtons) CHECK(buttonsAfter(s, b.button, true) == b.bit && buttonsAfter(s, b.button, false) == 0);
  // The test game keeps what it reads from the pad at 0x05000008.
  const auto read = [&] { return static_cast<uint16_t>(vb::workRam()[8] | vb::workRam()[9] << 8) >> 2; };
  buttonsAfter(s, 12, true);
  buttonsAfter(s, 13, true);
  buttonsAfter(s, 35, true);
  CHECK(frames(s, 4) && read() == vb::kRightDown);
  buttonsAfter(s, 13, false);
  CHECK(frames(s, 4) && read() == (vb::kRightDown | vb::kLeftLeft));
  buttonsAfter(s, 12, false);
  buttonsAfter(s, 35, false);
  JNI_CALL(nativeAnalog)(nullptr, nullptr, handle, 0, 0.9f, -0.9f, true);
  CHECK(frames(s, 4) && read() == (vb::kRightUp | vb::kRightRight));
  JNI_CALL(nativeAnalog)(nullptr, nullptr, handle, 0, 0.1f, 0.1f, true);
  CHECK(frames(s, 4) && read() == 0);

  // Cheats: into memory with every frame, into the ROM until they are taken out.
  uint8_t *ram = vb::workRam();
  CHECK(replaceCheats(s, {{"vb-raw", {"0500F000:A5", "0500F002:1234", "0500F004:89ABCDEF"}}, {"vb-raw", {"07030000:5A"}}}));
  const uint8_t before = rom[0x30000];
  CHECK(frames(s, 1) && ram[0xF000] == 0xA5 && ram[0xF002] == 0x34 && ram[0xF003] == 0x12 && ram[0xF004] == 0xEF && ram[0xF007] == 0x89);
  CHECK(vb::rom()[0x30000] == 0x5A);
  ram[0xF000] = 0;
  for (const char *bad : {"0500F000", "0500F000:1", "0500F000:123", "0400F000:12", "0500F00G:12", ""})
    CHECK(!replaceCheats(s, {{"vb-raw", {bad}}}));
  CHECK(!replaceCheats(s, {{"gb-raw", {"0500F000:12"}}}));
  CHECK(frames(s, 1) && ram[0xF000] == 0xA5); // the old ones are still there
  CHECK(replaceCheats(s, {}) && vb::rom()[0x30000] == before);
  ram[0xF000] = 0;
  CHECK(frames(s, 1) && ram[0xF000] == 0);

  // States: back to the same place; a damaged file or one of another game changes nothing.
  CHECK(sessionState(s, state, true));
  CHECK(frames(s, 3));
  const std::vector<uint32_t> shown(s->pixels, s->pixels + 384 * 224);
  CHECK(sessionState(s, state, false) && frames(s, 3));
  CHECK(std::equal(shown.begin(), shown.end(), s->pixels));
  auto file = readBytes(state);
  file.back() ^= 0x40;
  CHECK(writeBytes(state, file.data(), file.size()));
  std::vector<uint8_t> now, then;
  CHECK(vb::saveState(now) && !sessionState(s, state, false) && vb::saveState(then) && now == then);
  CHECK(saveEnvelope(state, s->rom + 1, now) && !sessionState(s, state, false));
  now.resize(now.size() / 2);
  CHECK(saveEnvelope(state, s->rom, now) && !sessionState(s, state, false) && frames(s, 1));

  // Options: every value the app offers, and nothing else.
  static const std::pair<const char *, std::vector<const char *>> kOptions[] = {
      {"colour_mode", {"game", "auto", "multicolor", "gradient", "tint"}},
      {"colour_palette", {"arcade", "neon", "candy", "fire_leaf", "tropical", "retro_pc", "jade", "ocean", "sunset", "ember", "frost", "toxic",
                          "lcd_light", "lcd_dark", "super_warm", "paper"}},
      {"colour_gradient", {"jade", "ocean", "sunset", "ember", "frost", "toxic"}},
      {"colour_tint", {"red", "orange", "yellow", "lime", "green", "mint", "sky", "cyan", "lavender", "white", "coral"}},
      {"colour_packs", {"true", "false"}},
      {"view_mode", {"right", "side_by_side", "side_by_side_tv", "cross_eyed", "top_bottom", "top_bottom_tv", "red_cyan", "green_magenta",
                     "amber_blue", "left"}},
      {"video_filter", {"nearest", "linear"}},
      {"low_battery", {"true", "false"}},
      {"audio_enabled", {"true", "false"}},
      {"run_ahead_frames", {"1", "4", "OFF"}}};
  for (const auto &[key, values] : kOptions) {
    for (const char *value : values) CHECK(sessionOption(s, key, value) && frames(s, 1));
    CHECK(!sessionOption(s, key, "nonsense"));
  }
  CHECK(!sessionOption(s, "nonsense", "true"));
  static constexpr struct { const char *view; int width, height; } kSizes[] = {
      {"side_by_side", 768, 224}, {"cross_eyed", 768, 224}, {"top_bottom", 384, 448}, {"red_cyan", 384, 224}, {"left", 384, 224}};
  for (const auto &size : kSizes)
    CHECK(sessionOption(s, "view_mode", size.view) && frames(s, 1) &&
          JNI_CALL(nativePicture)(nullptr, nullptr, handle) == (static_cast<jlong>(size.width) << 32 | size.height));

  // Save memory: no file while it is empty, then a file, which is there the next time.
  JNI_CALL(nativeFlushBattery)(nullptr, nullptr, handle);
  CHECK(access(battery.c_str(), F_OK) != 0);
  vb::saveRam()[0x123] = 0x77;
  destroySession(s);
  CHECK(readBytes(battery).size() == vb::kSaveRamSize);
  CHECK((s = createSession(launch)) && vb::saveRam()[0x123] == 0x77);
  destroySession(s);
  // The 8 KB other emulators write are taken; what is too big is kept aside.
  std::vector<uint8_t> small(8192, 0x11), big(vb::kSaveRamSize + 1, 0x22);
  CHECK(writeBytes(battery, small.data(), small.size()) && (s = createSession(launch)) && vb::saveRam()[8191] == 0x11 && !vb::saveRam()[8192]);
  destroySession(s);
  CHECK(writeBytes(battery, big.data(), big.size()) && (s = createSession(launch)) && !vb::saveRam()[0]);
  destroySession(s);
  CHECK(isAside(dir, "test.sav.incompatible-"));

  if (argc > 2) {
    const std::string packs = argv[2];
    const auto read = [&](const std::string &name) { return readBytes(packs + "/" + name); };
    const auto index = read("index.txt");
    std::ifstream lines(packs + "/index.txt");
    int count = 0;
    for (std::string line; std::getline(lines, line); ++count) {
      unsigned crc = 0, size = 0;
      char name[64] = {}, code[8] = {};
      int titleAt = 0;
      CHECK(std::sscanf(line.c_str(), "%x %u %63s %7s %n", &crc, &size, name, code, &titleAt) == 4 && titleAt);
      Picture byRom, byName, none;
      byRom.setGame({crc, size, "", "renamed"}, {}, read);
      byName.setGame({1, 1, "", line.substr(titleAt)}, {}, read);
      none.setGame({1, 1, "XYZE", "another"}, {}, read);
      CHECK(byRom.hasPack() && byName.hasPack() && !none.hasPack());
      // The player's own comes first, and a broken one is as good as none.
      Picture own, broken;
      own.setGame({1, 1, "", "another"}, read(name), read);
      broken.setGame({crc, size, "", "renamed"}, std::vector<uint8_t>(5000, 1), read);
      CHECK(own.hasPack() && broken.hasPack());
    }
    CHECK(count > 0);
    // A translation has another checksum; its code or its title tells what it is.
    const std::string first(index.begin(), std::find(index.begin(), index.end(), '\n'));
    char pack[64] = {};
    CHECK(std::sscanf(first.c_str(), "%*x %*u %63s", pack) == 1);
    const std::string invented = std::string("00000001 256 ") + pack + " VQQ Moon Harbour (Japan)\n00000002 256 " + pack + " - Tin-Can Duel! (Japan, USA) (Proto)";
    const auto own = [&](const std::string &name) { return name == "index.txt" ? std::vector<uint8_t>(invented.begin(), invented.end()) : read(name); };
    static constexpr struct { const char *code, *name; bool found; } kNames[] = {
        {"VQQE", "Harbor of the Moon (Japan) [T-En by Someone v1.0] [n]", true},
        {"VQQJ", "renamed", true},
        {"", "Moon Harbour (Japan) [T-En by A & B v2.0]", true},
        {"XXXE", "tin can duel", true},
        {"XXXE", "Tin-Can Duel 2 (Japan)", false},
        {"VQ", "(Japan)", false}};
    for (const auto &n : kNames) {
      Picture picture;
      picture.setGame({3, 256, n.code, n.name}, {}, own);
      CHECK(picture.hasPack() == n.found);
    }
    printf("%d games with a colour pack\n", count);
  }
  CHECK(load(launch) == 0);
  for (const auto &path : {game, dir + "/odd.vb", battery, state}) unlink(path.c_str());
  puts("PASS ECD VB session: pads, sticks, cheats, states, options, picture sizes, save memory, colour packs");
}
