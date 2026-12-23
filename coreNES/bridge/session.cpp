// SPDX-License-Identifier: GPL-3.0-or-later
#include "android_output.h"
#include "rewind_buffer.h"
#include "run_ahead.h"
#include "api/NstApiEmulator.hpp"
#include "api/NstApiCheats.hpp"
#include "typed_cheats.h"
#include "api/NstApiFds.hpp"
#include "api/NstApiInput.hpp"
#include "api/NstApiMachine.hpp"
#include "api/NstApiSound.hpp"
#include "api/NstApiUser.hpp"
#include "api/NstApiVideo.hpp"
#include "NstMachine.hpp"
#include "NstImage.hpp"
#include "NstFds.hpp"
#include <atomic>
#include <sstream>
using namespace Nes::Api;
static std::atomic<bool> occupied{false};
// Nestopia writes a changed disk only when the game is unloaded, and Android kills background
// apps without that. Its disk image is private, and an explicit instantiation may name a private
// member, so the pinned engine stays unmodified.
template <auto Member> struct DiskAccess {
  friend void saveDisk(const Nes::Core::Fds &fds) {
    const auto &disks = fds.*Member;
    if (!disks.writeProtected) disks.sides.Save();
  }
};
void saveDisk(const Nes::Core::Fds &fds);
template struct DiskAccess<&Nes::Core::Fds::disks>;
// A state restarts the clock that spaces the sound samples and rounds the length of a playing drum
// sample, which would be heard if it was done on every frame. The same way as above, both are kept
// aside and put back.
template <typename T> static void keepBytes(T &value, std::vector<uint8_t> &kept, bool putBack) {
  static_assert(std::is_trivially_copyable_v<T>);
  auto *bytes = reinterpret_cast<uint8_t *>(&value);
  if (putBack) std::copy(kept.begin(), kept.end(), bytes);
  else kept.assign(bytes, bytes + sizeof(value));
}
template <auto Clock, auto Drums> struct SoundAccess {
  friend void keepSound(Nes::Core::Apu &apu, std::vector<uint8_t> (&kept)[2], bool putBack) {
    keepBytes(apu.*Clock, kept[0], putBack);
    keepBytes(apu.*Drums, kept[1], putBack);
  }
};
void keepSound(Nes::Core::Apu &apu, std::vector<uint8_t> (&kept)[2], bool putBack);
template struct SoundAccess<&Nes::Core::Apu::cycles, &Nes::Core::Apu::dmc>;
struct Session {
  AndroidOutput output;
  Rewinder rewind;
  std::vector<uint8_t> rewindState;
  RunAhead runAhead;
  std::vector<uint8_t> presentSound[2];
  int samples = 0; // sound of the last frame, in `stereo`
  Session() { output.defaultAspect = 4.0 / 3; }
  Emulator emulator;
  Input::Controllers input;
  std::vector<uint32_t> pixels = std::vector<uint32_t>(256 * 240);
  int16_t stereo[4096]{};
  std::string battery;
  std::string diskPatch;
  uint64_t batteryHash = 0;
  size_t batterySize = 0;
  uint64_t diskPatchHash = 0;
  size_t diskPatchSize = 0;
  bool diskPatchInvalid = false;
  unsigned selectedDiskSide = 0;
  uint64_t rom = 0;
  bool loaded = false;
  ~Session() {
    if (loaded) {
      Machine(emulator).Power(false);
      Machine(emulator).Unload();
    }
    User::fileIoCallback.Set(nullptr, nullptr);
    occupied = false;
  }
};
static void NST_CALLBACK files(void *data, User::File &f) {
  auto *s = (Session *)data;
  switch (f.GetAction()) {
  case User::File::LOAD_FDS: {
    std::ifstream patch(s->diskPatch, std::ios::binary);
    if (patch && NES_FAILED(f.SetPatchContent(patch))) s->diskPatchInvalid = true;
    else if (!patch && access(s->diskPatch.c_str(), F_OK) == 0) s->diskPatchInvalid = true;
    break;
  }
  case User::File::SAVE_FDS: {
    std::ostringstream patch(std::ios::binary);
    if (NES_SUCCEEDED(f.GetPatchContent(User::File::PATCH_UPS, patch))) {
      auto bytes = patch.str();
      if (!bytes.empty())
        writeBytesIfChanged(s->diskPatch, bytes.data(), bytes.size(),
                            s->diskPatchHash, s->diskPatchSize, !s->output.paused);
    }
    break;
  }
  case User::File::LOAD_BATTERY:
  case User::File::LOAD_EEPROM: {
    auto b = readBytes(s->battery);
    if (!b.empty()) {
      s->batteryHash = hashBytes(b.data(), b.size());
      s->batterySize = b.size();
      f.SetContent(b.data(), b.size());
    }
    break;
  }
  case User::File::SAVE_BATTERY:
  case User::File::SAVE_EEPROM: {
    const void *p = nullptr;
    Nes::ulong n = 0;
    if (NES_SUCCEEDED(f.GetContent(p, n)) && p && n)
      writeBytesIfChanged(s->battery, p, n, s->batteryHash, s->batterySize, !s->output.paused);
    break;
  }
  default:
    break;
  }
}
#define JNI(name) Java_com_sbro_emucored_core_nes_NestopiaSessionEngine_##name
static bool replaceCheats(Session* s,const std::vector<TypedCheatInput>& inputs) {
  if(!s || !s->loaded)return false;
  std::vector<Cheats::Code> staged;
  for(const auto& block:inputs)for(const auto& line:block.lines) {
    Cheats::Code code;
    if(block.format=="nes-game-genie") {
      if(!cheatLineMatches(line,"[APZLGITYEOXUKSVN]{6}([APZLGITYEOXUKSVN]{2})?") || NES_FAILED(Cheats::GameGenieDecode(line.c_str(),code)))return false;
    } else if(block.format=="nes-raw-address-value") {
      if(!cheatLineMatches(line,"[0-9A-F]{4}:[0-9A-F]{2}(:[0-9A-F]{2})?"))return false;
      code.address=std::stoul(line.substr(0,4),nullptr,16);code.value=std::stoul(line.substr(5,2),nullptr,16);
      code.useCompare=line.size()==10; if(code.useCompare)code.compare=std::stoul(line.substr(8,2),nullptr,16);
    } else return false;
    staged.push_back(code);
  }
  Cheats api(s->emulator); std::vector<Cheats::Code> previous;
  for(unsigned i=0;i<api.NumCodes();++i){Cheats::Code c;if(NES_FAILED(api.GetCode(i,c)))return false;previous.push_back(c);}
  if(NES_FAILED(api.ClearCodes()))return false;
  for(const auto& code:staged)if(NES_FAILED(api.SetCode(code))) {
    api.ClearCodes();for(const auto& old:previous)api.SetCode(old);return false;
  }
  return true;
}
extern "C" JNIEXPORT jboolean JNICALL JNI(nativeCheats)(JNIEnv* env,jobject,jlong handle,jobjectArray formats,jobjectArray codes) {
  std::vector<TypedCheatInput> inputs; return typedCheatInputs(env,formats,codes,inputs) && replaceCheats(reinterpret_cast<Session*>(handle),inputs);
}
static Session *createSession(const std::string &path,
                              const std::string &battery,
                              const std::string &platform, bool audio = true,
                              const std::string &firmware = {}) {
  if (occupied.exchange(true))
    return 0;
  auto *s = new Session;
  s->battery = battery;
  s->diskPatch = battery + ".fds.ups";
  auto bytes = readBytes(path);
  if (bytes.empty()) {
    delete s;
    return 0;
  }
  s->rom = hashBytes(bytes.data(), bytes.size());
  User::fileIoCallback.Set(files, s);
  Fds drive(s->emulator);
  drive.SetBIOS(nullptr);
  if (!firmware.empty()) {
    auto biosBytes = readBytes(firmware);
    if (biosBytes.size() == 8192) {
      std::istringstream bios(std::string(reinterpret_cast<const char *>(biosBytes.data()), biosBytes.size()),
                              std::ios::binary);
      if (NES_FAILED(drive.SetBIOS(&bios))) { delete s; return 0; }
    }
  }
  std::ifstream file(path, std::ios::binary);
  Machine machine(s->emulator);
  const bool failed = NES_FAILED(machine.Load(file, Machine::FAVORED_NES_NTSC));
  if (s->diskPatchInvalid) {
    // A damaged disk save must not make the game unplayable: keep it aside and start clean.
    const bool aside = setAside(s->diskPatch, "bad");
    delete s;
    return aside ? createSession(path, battery, platform, audio, firmware) : 0;
  }
  if (failed) {
    delete s;
    return 0;
  }
  s->loaded = true;
  Video::RenderState r;
  r.width = 256;
  r.height = 240;
  r.bits.count = 32;
  r.bits.mask.r = 0xff;
  r.bits.mask.g = 0xff00;
  r.bits.mask.b = 0xff0000;
  r.filter = Video::RenderState::FILTER_NONE;
  if (NES_FAILED(Video(s->emulator).SetRenderState(r))) {
    delete s;
    return 0;
  }
  Sound(s->emulator).SetSampleRate(48000);
  Input(s->emulator).ConnectController(0, Input::PAD1);
  Input(s->emulator).ConnectController(1, Input::PAD2);
  if (NES_FAILED(machine.Power(true))) {
    delete s;
    return 0;
  }
  if (machine.Is(Machine::DISK) && NES_FAILED(drive.InsertDisk(0, 0))) {
    delete s;
    return 0;
  }
  s->output.guestRate = machine.GetMode() == Machine::PAL ? 50.0069789 : 60.0988139;
  if (audio)
    s->output.initAudio(48000, 2);
  return s;
}
extern "C" JNIEXPORT jlong JNICALL JNI(nativeCreate)(JNIEnv *e, jobject,
                                                     jstring path,
                                                     jstring battery,
                                                     jstring platform,
                                                     jstring firmware) {
  return (jlong)createSession(utf(e, path), utf(e, battery), utf(e, platform), true, utf(e, firmware));
}
extern "C" JNIEXPORT void JNICALL JNI(nativeDestroy)(JNIEnv *, jobject,
                                                     jlong h) {
  delete (Session *)h;
}
extern "C" JNIEXPORT void JNICALL JNI(nativeFlushBattery)(JNIEnv *, jobject,
                                                          jlong h) {
  auto *s = (Session *)h;
  if (!s || !s->loaded)
    return;
  Nes::Core::Machine &machine = s->emulator;
  if (!machine.image)
    return;
  if (Machine(s->emulator).Is(Machine::DISK)) {
    saveDisk(*static_cast<const Nes::Core::Fds *>(machine.image));
    return;
  }
  const Nes::uint regions = machine.image->NumMemoryRegions();
  std::vector<uint8_t> combined;
  const void *singleData = nullptr;
  size_t singleSize = 0;
  for (Nes::uint i = 0; i < regions; ++i) {
    const auto region = machine.image->GetMemoryRegion(i);
    if (!region.battery || !region.data || region.size == 0)
      continue;
    if (!singleData) {
      singleData = region.data;
      singleSize = region.size;
    } else {
      if (combined.empty()) {
        const auto *first = static_cast<const uint8_t *>(singleData);
        combined.assign(first, first + singleSize);
      }
      const auto *bytes = static_cast<const uint8_t *>(region.data);
      combined.insert(combined.end(), bytes, bytes + region.size);
    }
  }
  if (!combined.empty()) {
    writeBytesIfChanged(s->battery, combined.data(), combined.size(),
                        s->batteryHash, s->batterySize, !s->output.paused);
  } else if (singleData && singleSize > 0) {
    writeBytesIfChanged(s->battery, singleData, singleSize,
                        s->batteryHash, s->batterySize, !s->output.paused);
  }
}
static std::vector<uint8_t> state(Session *s);
static bool restore(Session *s, const std::vector<uint8_t> &b);
extern "C" JNIEXPORT jboolean JNICALL JNI(nativeFrame)(JNIEnv *, jobject,
                                                       jlong h) {
  auto *s = (Session *)h;
  if (!s || !s->loaded)
    return false;
  const bool goingBack = s->rewind.active();
  if (goingBack) {
    if (!s->rewind.step(s->rewindState))
      return true;
    restore(s, s->rewindState);
  }
  Video::Output v(s->pixels.data(), 256 * 4);
  int16_t pcm[2048];
  Sound::Output a(pcm, 2048);
  if (NES_FAILED(s->emulator.Execute(&v, &a, &s->input)))
    return false;
  s->samples = std::clamp<int>(a.length[0], 0, 2048);
  for (int i = 0; i < s->samples; i++) {
    s->stereo[i * 2] = pcm[i];
    s->stereo[i * 2 + 1] = pcm[i];
  }
  s->rewind.capture([s] { return state(s); });
  // A state of a disk game holds the whole changed disk, which is too much for every frame.
  if (const int lookAhead = s->runAhead.frames(s->output.speed, goingBack);
      lookAhead > 0 && !Machine(s->emulator).Is(Machine::DISK)) {
    if (const auto present = state(s); !present.empty()) {
      auto &apu = static_cast<Nes::Core::Machine &>(s->emulator).cpu.GetApu();
      keepSound(apu, s->presentSound, false);
      for (int i = 1; i <= lookAhead; i++)
        s->emulator.Execute(i < lookAhead ? nullptr : &v, nullptr, &s->input);
      restore(s, present);
      keepSound(apu, s->presentSound, true);
    }
  }
  s->output.present(s->pixels.data(), 256, 240);
  if (!goingBack)
    s->output.audioWrite(s->stereo, s->samples);
  return true;
}
extern "C" JNIEXPORT jdouble JNICALL JNI(nativeRate)(JNIEnv *, jobject,
                                                     jlong h) {
  auto *s = (Session *)h;
  if (!s || !s->loaded)
    return 60.0988139;
  return Machine(s->emulator).GetMode() == Machine::PAL
             ? 50.0069789
             : 60.0988139;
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
  auto *s = (Session *)h;
  if (!s || !s->loaded || player < 0 || player > 1)
    return;
  unsigned key = 0;
  switch (b) {
  case 0:
    key = 1;
    break;
  case 1:
    key = 2;
    break;
  case 4:
    key = 8;
    break;
  case 5:
    key = 4;
    break;
  case 10:
    key = 16;
    break;
  case 11:
    key = 32;
    break;
  case 12:
    key = 64;
    break;
  case 13:
    key = 128;
    break;
  }
  auto &buttons = s->input.pad[player].buttons;
  if (p)
    buttons |= key;
  else
    buttons &= ~key;
}
static std::vector<uint8_t> state(Session *s) {
  std::ostringstream out(std::ios::binary);
  if (NES_FAILED(Machine(s->emulator).SaveState(out, Machine::NO_COMPRESSION)))
    return {};
  auto b = out.str();
  return {b.begin(), b.end()};
}
static bool restore(Session *s, const std::vector<uint8_t> &b) {
  std::istringstream in(std::string(b.begin(), b.end()), std::ios::binary);
  return NES_SUCCEEDED(Machine(s->emulator).LoadState(in));
}
extern "C" JNIEXPORT jboolean JNICALL JNI(nativeStateFile)(JNIEnv *e, jobject,
                                                           jlong h,
                                                           jstring path,
                                                           jboolean save) {
  auto *s = (Session *)h;
  if (!s || !s->loaded)
    return false;
  if (save) {
    auto b = state(s);
    return !b.empty() && saveEnvelope(utf(e, path), s->rom, b);
  }
  auto b = loadEnvelope(utf(e, path), s->rom);
  if (b.empty())
    return false;
  auto previous = state(s);
  if (restore(s, b)) {
    s->output.flushAudio();
    return true;
  }
  if (!previous.empty())
    restore(s, previous);
  return false;
}
static bool applyDiskOption(Session *s, const std::string &key, const std::string &value) {
  if (!Machine(s->emulator).Is(Machine::DISK)) return false;
  Fds drive(s->emulator);
  if (key == "fds_ejected" && (value == "true" || value == "false")) {
    if (value == "true") {
      if (drive.IsAnyDiskInserted())
        s->selectedDiskSide = drive.GetCurrentDisk() * 2 + drive.GetCurrentDiskSide();
      return NES_SUCCEEDED(drive.EjectDisk());
    }
    return NES_SUCCEEDED(drive.InsertDisk(s->selectedDiskSide / 2, s->selectedDiskSide % 2));
  }
  if (key == "fds_disk_side" && !value.empty() && value.size() <= 3 &&
      value.find_first_not_of("0123456789") == std::string::npos) {
    unsigned side = std::stoul(value);
    if (side >= drive.GetNumSides()) return false;
    const bool inserted = drive.IsAnyDiskInserted();
    if (inserted && NES_FAILED(drive.EjectDisk())) return false;
    if (inserted && NES_FAILED(drive.InsertDisk(side / 2, side % 2))) return false;
    s->selectedDiskSide = side;
    return true;
  }
  return false;
}
extern "C" JNIEXPORT jboolean JNICALL JNI(nativeOption)(JNIEnv *e, jobject,
                                                        jlong h, jstring key,
                                                        jstring value) {
  auto *s = (Session *)h;
  if (!s || !s->loaded)
    return false;
  auto k = utf(e, key), v = utf(e, value);
  if (s->rewind.setOption(k, v)) return true;
  if (s->runAhead.setOption(k, v)) return true;
  if (s->output.setOutputOption(k, v)) return true;
  if (k == "aspect_ratio") return s->output.setAspectOption(v);
  if (k == "fds_disk_side" || k == "fds_ejected") return applyDiskOption(s, k, v);
  if (k == "audio_enabled" && (v == "true" || v == "false")) {
    s->output.muted = v == "false";
    return true;
  }
  if (k == "video_filter" && (v == "nearest" || v == "linear")) {
    s->output.linear = v == "linear";
    s->output.redrawPaused();
    return true;
  }
  if (k == "unlimited_sprites" && (v == "true" || v == "false")) {
    Video(s->emulator).EnableUnlimSprites(v == "true");
    return true;
  }
  return false;
}
