// SPDX-License-Identifier: GPL-3.0-or-later
#include "android_output.h"
#include "machine/machine.h"
#include "picture.h"
#include "rewind_buffer.h"
#include "run_ahead.h"
#include "typed_cheats.h"
#include <algorithm>
#include <android/asset_manager_jni.h>
#include <charconv>
#include <optional>
#include <sys/stat.h>

/** Bytes a cheat writes: into the console's memory before every frame, into the ROM once. */
struct CheatWrite {
  uint8_t *memory = nullptr;
  size_t size = 0; // of the whole memory; it repeats
  uint32_t offset = 0;
  uint32_t address = 0; // as the console sees it
  std::vector<uint8_t> value, original; // original: of a ROM, to take the cheat back
  bool rom = false;
  void put(const std::vector<uint8_t> &bytes) const {
    bool same = true;
    for (size_t i = 0; i < bytes.size(); ++i) {
      uint8_t &at = memory[(offset + i) & (size - 1)];
      same = same && at == bytes[i];
      at = bytes[i];
    }
    if (!same) vb::changed(address, static_cast<uint32_t>(bytes.size()));
  }
};

struct Session {
  AndroidOutput output;
  Rewinder rewind;
  std::vector<uint8_t> rewindState;
  RunAhead runAhead;
  std::vector<uint8_t> present; // where the game really is while a later frame is shown
  vb::SoundTail presentSound;
  Picture picture;
  std::vector<uint32_t> raw = std::vector<uint32_t>(vb::kWidth * vb::kHeight);
  const uint32_t *pixels = nullptr; // what was shown last
  std::vector<int16_t> samples;
  std::vector<CheatWrite> cheats;
  uint16_t pad = 0, leftStick = 0, rightStick = 0;
  std::string battery;
  uint64_t rom = 0, batteryHash = 0;
  size_t batterySize = 0;
  bool batteryReady = false;

  ~Session() {
    flushSave();
    vb::unload();
  }
  void flushSave() {
    if (!batteryReady) return;
    const uint8_t *ram = vb::saveRam();
    // Most games have no memory to save in: no file until something is there.
    if (!batterySize && std::all_of(ram, ram + vb::kSaveRamSize, [](uint8_t b) { return b == 0; })) return;
    writeBytesIfChanged(battery, ram, vb::kSaveRamSize, batteryHash, batterySize, !output.paused);
  }
  void run(uint32_t *to, bool sound) {
    for (const auto &cheat : cheats)
      if (!cheat.rom) cheat.put(cheat.value);
    samples.resize(2 * 2048);
    const int frames = vb::runFrame(to, samples.data(), 2048);
    samples.resize(sound ? 2 * frames : 0);
  }
  /** The pad cannot press opposite ways at once, and some games misbehave when it seems to. */
  void updatePad() {
    uint16_t buttons = pad | leftStick | rightStick;
    for (const uint16_t pair : {vb::kLeftLeft | vb::kLeftRight, vb::kLeftUp | vb::kLeftDown,
                                vb::kRightLeft | vb::kRightRight, vb::kRightUp | vb::kRightDown})
      if ((buttons & pair) == pair) buttons &= ~pair;
    vb::setButtons(buttons);
  }
};
// The engine keeps its state in globals: one game at a time.
static Session *active = nullptr;

/** `05001234:7F`: the address, then one, two or four bytes, written as a number (the low byte goes first). */
static std::optional<CheatWrite> parseCheat(const std::string &format, const std::string &line) {
  if (format != "vb-raw" || !cheatLineMatches(line, "[0-9A-F]{8}:([0-9A-F]{2}|[0-9A-F]{4}|[0-9A-F]{8})")) return {};
  uint32_t address = 0, value = 0;
  std::from_chars(line.data(), line.data() + 8, address, 16);
  std::from_chars(line.data() + 9, line.data() + line.size(), value, 16);
  CheatWrite cheat;
  switch (address >> 24) {
  case 5: cheat.memory = vb::workRam(); cheat.size = vb::kWorkRamSize; break;
  case 6: cheat.memory = vb::saveRam(); cheat.size = vb::kSaveRamSize; break;
  case 7: cheat.memory = vb::rom(); cheat.size = vb::romSize(); cheat.rom = true; break;
  default: return {};
  }
  cheat.offset = address & (cheat.size - 1);
  cheat.address = address;
  for (size_t i = 0; i < (line.size() - 9) / 2; ++i) cheat.value.push_back(static_cast<uint8_t>(value >> (8 * i)));
  return cheat;
}
static bool replaceCheats(Session *s, const std::vector<TypedCheatInput> &codes) {
  if (!s) return false;
  std::vector<CheatWrite> list;
  for (const auto &block : codes)
    for (const auto &line : block.lines) {
      auto cheat = parseCheat(block.format, line);
      if (!cheat) return false; // the old ones stay
      list.push_back(std::move(*cheat));
    }
  for (auto cheat = s->cheats.rbegin(); cheat != s->cheats.rend(); ++cheat)
    if (cheat->rom) cheat->put(cheat->original);
  for (auto &cheat : list)
    if (cheat.rom) {
      for (size_t i = 0; i < cheat.value.size(); ++i) cheat.original.push_back(cheat.memory[(cheat.offset + i) & (cheat.size - 1)]);
      cheat.put(cheat.value);
    }
  s->cheats = std::move(list);
  return true;
}

/** False if the file is there and cannot be read: then the game must not start and write over it. */
static bool loadBattery(Session *s) {
  struct stat info{};
  if (stat(s->battery.c_str(), &info) != 0) return errno == ENOENT;
  if (!S_ISREG(info.st_mode)) return false;
  if (info.st_size == 0) return true;
  if (info.st_size > static_cast<off_t>(vb::kSaveRamSize)) return setAside(s->battery, "incompatible");
  const auto bytes = readBytes(s->battery);
  if (bytes.size() != static_cast<size_t>(info.st_size)) return false;
  // Other emulators keep only the 8 KB most cartridges have.
  std::copy(bytes.begin(), bytes.end(), vb::saveRam());
  s->batteryHash = hashBytes(bytes.data(), bytes.size());
  s->batterySize = bytes.size();
  return true;
}

struct Launch {
  std::string path, battery;
  std::string name;       // of the game's file, without the extension
  std::string colourPack; // the player's own, or empty
  Picture::BuiltIn builtIn = [](const std::string &) { return std::vector<uint8_t>(); };
  bool audio = true;
};
static Session *createSession(const Launch &launch) {
  if (active) return nullptr;
  const auto bytes = readBytes(launch.path);
  if (!vb::load(bytes.data(), bytes.size())) return nullptr;
  auto *s = new Session;
  s->battery = launch.battery;
  s->output.guestRate = vb::kFrameRate;
  s->output.setInputSampleRate(vb::kSampleRate);
  s->rom = hashBytes(bytes.data(), bytes.size());
  if (!loadBattery(s)) {
    delete s;
    return nullptr;
  }
  s->picture.setGame(Picture::Game::of(bytes, launch.name), launch.colourPack.empty() ? std::vector<uint8_t>() : readBytes(launch.colourPack), launch.builtIn);
  if (launch.audio) s->output.initAudio(48000);
  s->batteryReady = true;
  active = s;
  return s;
}
static void destroySession(Session *s) {
  if (!s) return;
  delete s;
  active = nullptr;
}
/** Runs one frame and leaves the picture in s->pixels. False: going back, and the picture stays as it is. */
static bool runSession(Session *s) {
  const bool goingBack = s->rewind.active();
  if (goingBack) {
    if (!s->rewind.step(s->rewindState)) return false;
    vb::loadState(s->rewindState.data(), s->rewindState.size());
  }
  const int lookAhead = s->runAhead.frames(s->output.speed, goingBack);
  s->run(lookAhead ? nullptr : s->raw.data(), !goingBack);
  s->rewind.capture([] {
    std::vector<uint8_t> state;
    vb::saveState(state);
    return state;
  });
  if (lookAhead > 0 && vb::lookAhead(s->present, s->presentSound)) {
    const std::vector<int16_t> heard = s->samples;
    for (int i = 1; i <= lookAhead; ++i) s->run(i == lookAhead ? s->raw.data() : nullptr, false);
    s->pixels = s->picture.draw(s->raw.data()); // while the colours of that frame are there
    vb::lookBack(s->present, s->presentSound);
    s->samples = heard;
    return true;
  }
  if (lookAhead) s->run(s->raw.data(), false); // (no state could be taken: cannot happen)
  s->pixels = s->picture.draw(s->raw.data());
  return true;
}
static bool sessionState(Session *s, const std::string &path, bool save) {
  std::vector<uint8_t> state, previous;
  if (save) return vb::saveState(state) && saveEnvelope(path, s->rom, state);
  state = loadEnvelope(path, s->rom);
  if (state.empty() || !vb::saveState(previous)) return false;
  if (vb::loadState(state.data(), state.size())) {
    s->output.flushAudio();
    return true;
  }
  vb::loadState(previous.data(), previous.size());
  return false;
}
static bool sessionOption(Session *s, const std::string &key, const std::string &value) {
  if (s->rewind.setOption(key, value) || s->runAhead.setOption(key, value) || s->output.setOutputOption(key, value)) return true;
  if (s->picture.setOption(key, value)) {
    s->output.defaultAspect = s->picture.aspect();
    return true;
  }
  if (key == "aspect_ratio") return s->output.setAspectOption(value);
  const bool on = value == "true";
  if (key == "audio_enabled" && (on || value == "false")) {
    s->output.muted = !on;
    return true;
  }
  if (key == "low_battery" && (on || value == "false")) {
    vb::setLowBattery(on);
    return true;
  }
  if (key == "video_filter" && (value == "nearest" || value == "linear")) {
    s->output.linear = value == "linear";
    s->output.redrawPaused();
    return true;
  }
  return false;
}
/** button: the app's EngineButton by its place there. */
static uint16_t padBit(int button) {
  switch (button) {
  case 0: return vb::kA;
  case 1: return vb::kB;
  case 4: return vb::kStart;
  case 5: return vb::kSelect;
  case 6: return vb::kL;
  case 7: return vb::kR;
  case 10: return vb::kLeftUp;
  case 11: return vb::kLeftDown;
  case 12: return vb::kLeftLeft;
  case 13: return vb::kLeftRight;
  case 34: return vb::kRightUp;
  case 35: return vb::kRightDown;
  case 36: return vb::kRightLeft;
  case 37: return vb::kRightRight;
  default: return 0;
  }
}
/** A stick as one of the pads. y grows downwards. */
static uint16_t stickBits(float x, float y, bool right) {
  constexpr float kFar = 0.4f;
  uint16_t bits = 0;
  if (x < -kFar) bits |= right ? vb::kRightLeft : vb::kLeftLeft;
  if (x > kFar) bits |= right ? vb::kRightRight : vb::kLeftRight;
  if (y < -kFar) bits |= right ? vb::kRightUp : vb::kLeftUp;
  if (y > kFar) bits |= right ? vb::kRightDown : vb::kLeftDown;
  return bits;
}

#define JNI(type, name) extern "C" JNIEXPORT type JNICALL Java_com_sbro_emucored_core_vb_EcdVbSessionEngine_##name
JNI(jlong, nativeCreate)(JNIEnv *e, jobject, jobject assets, jstring path, jstring battery, jstring name, jstring colourPack) {
  Launch launch{utf(e, path), utf(e, battery), utf(e, name), utf(e, colourPack)};
  if (AAssetManager *manager = assets ? AAssetManager_fromJava(e, assets) : nullptr)
    launch.builtIn = [manager](const std::string &file) {
      std::vector<uint8_t> bytes;
      if (AAsset *asset = AAssetManager_open(manager, ("vb/colours/" + file).c_str(), AASSET_MODE_STREAMING)) {
        bytes.resize(static_cast<size_t>(AAsset_getLength64(asset)));
        size_t have = 0;
        for (int n; have < bytes.size() && (n = AAsset_read(asset, bytes.data() + have, bytes.size() - have)) > 0;) have += n;
        AAsset_close(asset);
        bytes.resize(have);
      }
      return bytes;
    };
  return reinterpret_cast<jlong>(createSession(launch));
}
JNI(void, nativeDestroy)(JNIEnv *, jobject, jlong h) { destroySession(reinterpret_cast<Session *>(h)); }
JNI(jboolean, nativeFrame)(JNIEnv *, jobject, jlong h) {
  auto *s = reinterpret_cast<Session *>(h);
  if (!s) return false;
  if (!runSession(s)) return true;
  s->output.present(s->pixels, s->picture.width(), s->picture.height(), true);
  if (!s->samples.empty()) s->output.audioWrite(s->samples.data(), s->samples.size() / 2);
  return true;
}
JNI(jdouble, nativeRate)(JNIEnv *, jobject) { return vb::kFrameRate; }
JNI(jlong, nativePicture)(JNIEnv *, jobject, jlong h) {
  auto *s = reinterpret_cast<Session *>(h);
  return s ? static_cast<jlong>(s->picture.width()) << 32 | s->picture.height() : 0;
}
JNI(jboolean, nativeHasColourPack)(JNIEnv *, jobject, jlong h) {
  auto *s = reinterpret_cast<Session *>(h);
  return s && s->picture.hasPack();
}
JNI(void, nativeSurface)(JNIEnv *e, jobject, jlong h, jobject surface) {
  if (auto *s = reinterpret_cast<Session *>(h)) s->output.attach(e, surface);
}
JNI(void, nativePause)(JNIEnv *, jobject, jlong h, jboolean paused) {
  if (auto *s = reinterpret_cast<Session *>(h)) s->output.pause(paused);
}
JNI(void, nativeButton)(JNIEnv *, jobject, jlong h, jint player, jint button, jboolean pressed) {
  auto *s = reinterpret_cast<Session *>(h);
  if (!s || player) return;
  if (pressed) s->pad |= padBit(button);
  else s->pad &= ~padBit(button);
  s->updatePad();
}
JNI(void, nativeAnalog)(JNIEnv *, jobject, jlong h, jint player, jfloat x, jfloat y, jboolean secondary) {
  auto *s = reinterpret_cast<Session *>(h);
  if (!s || player) return;
  (secondary ? s->rightStick : s->leftStick) = stickBits(x, y, secondary);
  s->updatePad();
}
JNI(jboolean, nativeStateFile)(JNIEnv *e, jobject, jlong h, jstring path, jboolean save) {
  auto *s = reinterpret_cast<Session *>(h);
  return s && sessionState(s, utf(e, path), save);
}
JNI(void, nativeFlushBattery)(JNIEnv *, jobject, jlong h) {
  if (auto *s = reinterpret_cast<Session *>(h)) s->flushSave();
}
JNI(jboolean, nativeCheats)(JNIEnv *e, jobject, jlong h, jobjectArray formats, jobjectArray codes) {
  std::vector<TypedCheatInput> inputs;
  return typedCheatInputs(e, formats, codes, inputs) && replaceCheats(reinterpret_cast<Session *>(h), inputs);
}
JNI(jboolean, nativeOption)(JNIEnv *e, jobject, jlong h, jstring key, jstring value) {
  auto *s = reinterpret_cast<Session *>(h);
  return s && sessionOption(s, utf(e, key), utf(e, value));
}
