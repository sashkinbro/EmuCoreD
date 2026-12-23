// SPDX-License-Identifier: GPL-3.0-or-later
#include "android_output.h"
#include "rewind_buffer.h"
#include "run_ahead.h"
#include <mgba-util/audio-buffer.h>
#include <mgba-util/vfs.h>
#include <mgba/core/config.h>
#include <mgba/core/core.h>
#include <mgba/core/cheats.h>
#include <mgba/core/serialize.h>
#include <mgba/internal/gba/cheats.h>
#include "typed_cheats.h"
#include <mgba/core/log.h>
#include <mgba/gba/core.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/savedata.h>
#include <algorithm>
#include <charconv>
static void silentLog(mLogger *, int, mLogLevel, const char *, va_list) {}
static mLogger quietLogger{silentLog, nullptr};
struct Session {
  struct AudioRateStream {
    mAVStream av{};
    Session *session = nullptr;
  };
  struct RumbleMotor {
    mRumbleIntegrator integrator{};
    Session *session = nullptr;
  };
  AndroidOutput output;
  Rewinder rewind;
  std::vector<uint8_t> rewindState;
  RunAhead runAhead;
  mCore *scout = nullptr; // plays the frames shown ahead
  std::vector<uint8_t> present;
  std::vector<TypedCheatInput> cheats;
  std::string path;
  std::vector<int16_t> samples;
  AudioRateStream avStream;
  RumbleMotor rumble;
  mCore *core = nullptr;
  std::vector<uint32_t> pixels = std::vector<uint32_t>(240 * 160);
  std::string battery;
  uint64_t rom = 0;
  uint64_t saveHash = 0;
  size_t saveSize = 0;
  VFile *saveFile = nullptr;
  bool batteryReady = false;
  // Strength of the cartridge's motor, 0..255; Kotlin asks for it after every frame.
  int motor = 0;
  bool motorChanged = false;
  void setMotor(double strength) {
    const int value = strength > 0 ? std::clamp(static_cast<int>(strength * 255 + 0.5), 1, 255) : 0;
    if (value == motor) return;
    motor = value;
    motorChanged = true;
  }
  ~Session() {
    flushSave();
    close(scout);
    close(core);
  }
  static void close(mCore *&core) {
    if (!core) return;
    mCoreConfigDeinit(&core->config);
    core->deinit(core);
    core = nullptr;
  }
  void flushSave() {
    if (core && batteryReady && saveFile) {
      GBASavedataRTCWrite(&((GBA *)core->board)->memory.savedata);
      auto n = saveFile->size(saveFile);
      if (n > 0) {
        std::vector<uint8_t> data(n);
        saveFile->seek(saveFile, 0, SEEK_SET);
        if (saveFile->read(saveFile, data.data(), n) == n)
          writeBytesIfChanged(battery, data.data(), n, saveHash, saveSize, !output.paused);
      }
    }
  }
};
#ifdef EMUCORED_SESSION_CONTRACT
// Fault injection is absent from the production shared library.
static bool (*allowBatteryInitialization)(Session *) = nullptr;
#endif
#define JNI(name) Java_com_sbro_emucored_core_gba_MgbaSessionEngine_##name
static bool installCheats(mCore* core,const std::vector<TypedCheatInput>& codes) {
  auto* device=core->cheatDevice(core); if(!device)return false;
  std::vector<mCheatSet*> staged;
  auto discard=[&] {for(auto* set:staged)mCheatSetDeinit(set);};
  for(const auto& block:codes) {
    int type=block.format=="gba-codebreaker"?GBA_CHEAT_CODEBREAKER:block.format=="gba-action-replay"?GBA_CHEAT_PRO_ACTION_REPLAY:block.format=="gba-gameshark"?GBA_CHEAT_GAMESHARK:-1;
    if(type<0){discard();return false;}
    auto* set=device->createSet(device,"EmuCoreD"); if(!set){discard();return false;} staged.push_back(set);
    const char* pattern=type==GBA_CHEAT_CODEBREAKER?"[0-9A-F]{8} [0-9A-F]{4}":"[0-9A-F]{8} [0-9A-F]{8}";
    for(const auto& line:block.lines)if(!cheatLineMatches(line,pattern) || !mCheatAddLine(set,line.c_str(),type)){discard();return false;}
    const auto* parsed=reinterpret_cast<GBACheatSet*>(set);
    if(parsed->incompleteCheat!=size_t(-1) || parsed->incompletePatch || parsed->remainingAddresses){discard();return false;}
  }
  while(mCheatSetsSize(&device->cheats)) {
    auto* old=*mCheatSetsGetPointer(&device->cheats,0); old->enabled=false;
    mCheatRefresh(device,old); mCheatRemoveSet(device,old); mCheatSetDeinit(old);
  }
  for(auto* set:staged){set->enabled=true;mCheatAddSet(device,set);}
  return true;
}
static bool replaceCheats(Session* s,const std::vector<TypedCheatInput>& codes) {
  if(!s || !s->core || !installCheats(s->core,codes))return false;
  s->cheats=codes;
  if(s->scout)installCheats(s->scout,codes);
  return true;
}
/// A console with the game in it, drawing into [pixels]; not started yet.
static mCore *openGame(const std::string &path, uint32_t *pixels) {
  mCore *core = GBACoreCreate();
  if (!core || !core->init(core)) return nullptr;
  mCoreInitConfig(core, nullptr);
  core->opts.useBios = false;
  core->opts.skipBios = true;
  auto *f = VFileOpen(path.c_str(), O_RDONLY);
  if (!f || !core->isROM(f) || !core->loadROM(core, f)) {
    if (f) f->close(f);
    Session::close(core);
    return nullptr;
  }
  core->setVideoBuffer(core, pixels, 240);
  core->setAudioBufferSize(core, 8192);
  return core;
}
extern "C" JNIEXPORT jboolean JNICALL JNI(nativeCheats)(JNIEnv* env,jobject,jlong handle,jobjectArray formats,jobjectArray codes) {
  std::vector<TypedCheatInput> inputs; return typedCheatInputs(env,formats,codes,inputs) && replaceCheats(reinterpret_cast<Session*>(handle),inputs);
}
static Session *createSession(const std::string &path,
                              const std::string &battery,
                              const std::string &platform, bool audio = true) {
  mLogSetThreadLogger(&quietLogger);
  auto bytes = readBytes(path);
  if (bytes.empty())
    return 0;
  auto *s = new Session;
  s->battery = battery;
  s->output.guestRate = 59.72750057;
  s->rom = hashBytes(bytes.data(), bytes.size());
  s->path = path;
  s->core = openGame(path, s->pixels.data());
  if (!s->core) {
    delete s;
    return 0;
  }
  s->avStream.session = s;
  s->avStream.av.audioRateChanged = [](mAVStream *av, unsigned rate) {
    auto *holder = reinterpret_cast<Session::AudioRateStream *>(av);
    if (holder && holder->session && rate > 0) {
      holder->session->output.setInputSampleRate(static_cast<int>(rate));
    }
  };
  s->core->setAVStream(s->core, &s->avStream.av);
  mRumbleIntegratorInit(&s->rumble.integrator);
  s->rumble.session = s;
  s->rumble.integrator.setRumble = [](mRumbleIntegrator *integrator, float strength) {
    reinterpret_cast<Session::RumbleMotor *>(integrator)->session->setMotor(strength);
  };
  s->core->setPeripheral(s->core, mPERIPH_RUMBLE, &s->rumble.integrator.d);
  auto save = readBytes(s->battery);
  if (!save.empty()) {
    s->saveHash = hashBytes(save.data(), save.size());
    s->saveSize = save.size();
  }
  s->saveFile = VFileMemChunk(save.data(), save.size());
  if (!s->saveFile || !s->core->loadSave(s->core, s->saveFile)) {
    if (s->saveFile) {
      s->saveFile->close(s->saveFile);
      s->saveFile = nullptr;
    }
    delete s;
    return 0;
  }
#ifdef EMUCORED_SESSION_CONTRACT
  if (allowBatteryInitialization && !allowBatteryInitialization(s)) {
    delete s;
    return 0;
  }
#endif
  s->core->reset(s->core);
  s->output.setInputSampleRate(static_cast<int>(s->core->audioSampleRate(s->core)));
  if (audio)
    s->output.initAudio(48000, 2);
  s->batteryReady = true;
  return s;
}
extern "C" JNIEXPORT jlong JNICALL JNI(nativeCreate)(JNIEnv *e, jobject,
                                                     jstring path,
                                                     jstring battery,
                                                     jstring platform) {
  return (jlong)createSession(utf(e, path), utf(e, battery), utf(e, platform));
}
extern "C" JNIEXPORT void JNICALL JNI(nativeDestroy)(JNIEnv *, jobject,
                                                     jlong h) {
  delete (Session *)h;
}
/// Draws the picture [frames] later. A second copy of the console plays them: a state of this core does
/// not bring back every detail, and the game itself must not notice that somebody looked ahead.
static void showAhead(Session *s, int frames) {
  if (!s->scout) {
    s->scout = openGame(s->path, s->pixels.data());
    if (!s->scout) return;
    s->scout->reset(s->scout);
    installCheats(s->scout, s->cheats);
  }
  s->present.resize(s->core->stateSize(s->core));
  if (!s->core->saveState(s->core, s->present.data()) || !s->scout->loadState(s->scout, s->present.data()))
    return;
  auto *from = static_cast<GBA *>(s->core->board), *to = static_cast<GBA *>(s->scout->board);
  to->idleOptimization = from->idleOptimization;
  to->idleLoop = from->idleLoop;
  to->allowOpposingDirections = from->allowOpposingDirections;
  // The battery is not part of a state.
  const auto &battery = from->memory.savedata;
  auto &copy = to->memory.savedata;
  if (battery.data && copy.data && battery.type == copy.type)
    memcpy(copy.data, battery.data, GBASavedataSize(&battery));
  s->scout->setKeys(s->scout, s->core->getKeys(s->core));
  for (int i = 0; i < frames; i++) {
    s->scout->runFrame(s->scout);
    mAudioBufferClear(s->scout->getAudioBuffer(s->scout));
  }
}
extern "C" JNIEXPORT jboolean JNICALL JNI(nativeFrame)(JNIEnv *, jobject,
                                                       jlong h) {
  auto *s = (Session *)h;
  if (!s || !s->core)
    return false;
  const bool goingBack = s->rewind.active();
  if (goingBack) {
    if (!s->rewind.step(s->rewindState))
      return true;
    s->core->loadState(s->core, s->rewindState.data());
  }
  s->core->runFrame(s->core);
  auto *a = s->core->getAudioBuffer(s->core);
  s->samples.resize(mAudioBufferAvailable(a) * 2);
  s->samples.resize(mAudioBufferRead(a, s->samples.data(), s->samples.size() / 2) * 2);
  s->rewind.capture([s] {
    std::vector<uint8_t> state(s->core->stateSize(s->core));
    if (!s->core->saveState(s->core, state.data()))
      state.clear();
    return state;
  });
  if (const int lookAhead = s->runAhead.frames(s->output.speed, goingBack)) showAhead(s, lookAhead);
  s->output.present(s->pixels.data(), 240, 160);
  if (!goingBack)
    s->output.audioWrite(s->samples.data(), static_cast<int>(s->samples.size() / 2));
  return true;
}
/// The motor's strength if it has changed since the last call, otherwise -1.
extern "C" JNIEXPORT jlong JNICALL JNI(nativeRumble)(JNIEnv *, jobject, jlong h) {
  auto *s = (Session *)h;
  if (!s || !s->motorChanged)
    return -1;
  s->motorChanged = false;
  return s->motor;
}
extern "C" JNIEXPORT jdouble JNICALL JNI(nativeRate)(JNIEnv *, jobject) {
  return 59.72750057;
}
extern "C" JNIEXPORT void JNICALL JNI(nativeSurface)(JNIEnv *e, jobject,
                                                     jlong h, jobject surface) {
  auto *s = (Session *)h;
  if (s) s->output.attach(e, surface);
}
extern "C" JNIEXPORT void JNICALL JNI(nativePause)(JNIEnv *, jobject, jlong h,
                                                   jboolean p) {
  auto *s = (Session *)h;
  if (s) s->output.pause(p);
}
extern "C" JNIEXPORT void JNICALL JNI(nativeButton)(JNIEnv *, jobject, jlong h,
                                                    jint player, jint b,
                                                    jboolean p) {
  if (player != 0)
    return;
  int key = -1;
  switch (b) {
  case 0:
    key = 0;
    break;
  case 1:
    key = 1;
    break;
  case 4:
    key = 3;
    break;
  case 5:
    key = 2;
    break;
  case 6:
    key = 9;
    break;
  case 7:
    key = 8;
    break;
  case 10:
    key = 6;
    break;
  case 11:
    key = 7;
    break;
  case 12:
    key = 5;
    break;
  case 13:
    key = 4;
    break;
  }
  if (key >= 0) {
    auto *s = (Session *)h;
    if (!s || !s->core)
      return;
    if (p)
      s->core->addKeys(s->core, 1 << key);
    else
      s->core->clearKeys(s->core, 1 << key);
  }
}
static bool readAllVFile(VFile *vf, std::vector<uint8_t> &out) {
  if (!vf) return false;
  ssize_t n = vf->size(vf);
  if (n <= 0) return false;
  out.resize(static_cast<size_t>(n));
  vf->seek(vf, 0, SEEK_SET);
  return vf->read(vf, out.data(), n) == n;
}
extern "C" JNIEXPORT jboolean JNICALL JNI(nativeStateFile)(JNIEnv *e, jobject,
                                                           jlong h,
                                                           jstring path,
                                                           jboolean save) {
  auto *s = (Session *)h;
  if (!s || !s->core)
    return false;
  const std::string statePath = utf(e, path);
  std::vector<uint8_t> b;
  if (save) {
    VFile *vf = VFileMemChunk(nullptr, 0);
    if (!vf) return false;
    bool ok = mCoreSaveStateNamed(s->core, vf, SAVESTATE_SAVEDATA | SAVESTATE_RTC) &&
              readAllVFile(vf, b) &&
              saveEnvelope(statePath, s->rom, b);
    vf->close(vf);
    return ok;
  }
  b = loadEnvelope(statePath, s->rom);
  if (b.empty())
    return false;
  VFile *prev = VFileMemChunk(nullptr, 0);
  const bool havePrev = prev && mCoreSaveStateNamed(s->core, prev, SAVESTATE_SAVEDATA | SAVESTATE_RTC);
  bool loaded = false;
  if (b.size() == s->core->stateSize(s->core)) {
    loaded = s->core->loadState(s->core, b.data());
  } else {
    VFile *vf = VFileFromConstMemory(b.data(), b.size());
    if (vf) {
      loaded = mCoreLoadStateNamed(s->core, vf, SAVESTATE_SAVEDATA | SAVESTATE_RTC);
      vf->close(vf);
    }
  }
  if (loaded) {
    if (auto *ab = s->core->getAudioBuffer(s->core)) {
      mAudioBufferClear(ab);
    }
    s->output.flushAudio();
    if (prev) prev->close(prev);
    return true;
  }
  if (havePrev) {
    prev->seek(prev, 0, SEEK_SET);
    mCoreLoadStateNamed(s->core, prev, SAVESTATE_SAVEDATA | SAVESTATE_RTC);
  }
  if (prev) prev->close(prev);
  return false;
}
extern "C" JNIEXPORT void JNICALL JNI(nativeFlushBattery)(JNIEnv *, jobject, jlong h) {
  auto *s = (Session *)h;
  if (s) s->flushSave();
}
extern "C" JNIEXPORT jboolean JNICALL JNI(nativeOption)(JNIEnv *e, jobject,
                                                        jlong h, jstring key,
                                                        jstring value) {
  auto *s = (Session *)h;
  if (!s || !s->core)
    return false;
  auto k = utf(e, key), v = utf(e, value);
  if (s->rewind.setOption(k, v)) return true;
  if (s->runAhead.setOption(k, v)) {
    if (v == "OFF") Session::close(s->scout);
    return true;
  }
  if (s->output.setOutputOption(k, v)) return true;
  if (k == "aspect_ratio") return s->output.setAspectOption(v);
  if (k == "audio_enabled" && (v == "true" || v == "false")) {
    s->output.muted = v == "false";
    return true;
  }
  if (k == "video_filter" && (v == "nearest" || v == "linear")) {
    s->output.linear = v == "linear";
    s->output.redrawPaused();
    return true;
  }
  if (k == "volume" || k == "frameskip") {
    int n = -1;
    auto parsed = std::from_chars(v.data(), v.data() + v.size(), n);
    const int maximum = k == "volume" ? 100 : 10;
    if (parsed.ec != std::errc{} || parsed.ptr != v.data() + v.size() || n < 0 || n > maximum) return false;
    if (k == "volume") s->core->opts.volume = (n * 256 + 50) / 100;
    else s->core->opts.frameskip = n;
    s->core->reloadConfigOption(s->core, nullptr, nullptr);
    return true;
  }
  if (k == "idle_optimization") {
    auto* gba = static_cast<GBA*>(s->core->board);
    if (v == "ignore") gba->idleOptimization = IDLE_LOOP_IGNORE;
    else if (v == "remove") gba->idleOptimization = IDLE_LOOP_REMOVE;
    else if (v == "detect") gba->idleOptimization = gba->idleLoop == GBA_IDLE_LOOP_NONE ? IDLE_LOOP_DETECT : IDLE_LOOP_REMOVE;
    else return false;
    return true;
  }
  if (k == "allow_opposing_directions" && (v == "true" || v == "false")) {
    static_cast<GBA*>(s->core->board)->allowOpposingDirections = v == "true";
    return true;
  }
  return false;
}
