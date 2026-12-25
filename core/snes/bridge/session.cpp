// SPDX-License-Identifier: GPL-3.0-or-later
#include "android_output.h"
#include "libretro.h"
#include "rewind_buffer.h"
#include "typed_cheats.h"
#include <map>
#include <memory>
#include <mutex>
extern "C" void emucored_ecd_init();
extern "C" void emucored_ecd_deinit();
extern "C" void emucored_ecd_sync_audio_buffer();
extern "C" bool emucored_ecd_loaded();
extern "C" void emucored_ecd_save_sram();
extern "C" bool emucored_ecd_valid_cheat(const char*);
extern "C" bool emucored_ecd_load_game(const char* path);
extern "C" bool emucored_ecd_fast_mode(const char* name);
namespace {
struct Session {
    AndroidOutput output;
    Rewinder rewind{4}; // a ecd state costs more than those of the smaller consoles
    std::vector<uint8_t> rewindState;
    size_t stateSize = 0;
    Session() { output.defaultAspect = 4.0 / 3; }
    uint64_t romHash = 0;
    std::string directory;
    std::map<std::string, std::string> options{{"ecd_ppu_fast","ON"}, {"ecd_dsp_fast","ON"}, {"ecd_entropy","Low"}};
    uint16_t buttons[4]{};
    std::vector<uint32_t> rgba;
    // Values the loaded game needs or was started with; they win over the selected options.
    std::map<std::string, std::string> fixed;
    struct SavedFile { uint64_t hash = 0; size_t size = 0; };
    std::map<std::string, SavedFile> saves;
    bool optionsChanged = true;
};
Session* active = nullptr;
std::mutex ownership;
bool applyOptionValue(Session& s, const std::string& k, const std::string& v);
bool environment(unsigned command, void* data) {
    if (!active) return false;
    switch (command) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *static_cast<retro_pixel_format*>(data) == RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *static_cast<const char**>(data) = active->directory.c_str(); return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* variable = static_cast<retro_variable*>(data);
        // Upstream publishes the shorter SA1/SFX keys but queries legacy aliases.
        std::string key = variable->key;
        if (key == "ecd_cpu_sa1_overclock") key = "ecd_sa1_overclock";
        if (key == "ecd_cpu_sfx_overclock") key = "ecd_sfx_overclock";
        if (auto forced = active->fixed.find(key); forced != active->fixed.end()) {
            variable->value = forced->second.c_str(); return true;
        }
        auto found = active->options.find(key);
        if (found == active->options.end()) return false;
        variable->value = found->second.c_str(); return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *static_cast<bool*>(data) = active->optionsChanged; active->optionsChanged = false; return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY: return true;
    case RETRO_ENVIRONMENT_GET_FASTFORWARDING: *static_cast<bool*>(data) = active->output.speed > 1; return true;
    default: return false;
    }
}
void video(const void* data, unsigned width, unsigned height, size_t pitch) {
    if (!active || !data || data == RETRO_HW_FRAME_BUFFER_VALID || !width || !height || width > 4096 || height > 4096) return;
    if (pitch == size_t(width) * sizeof(uint32_t)) {
        active->output.present(static_cast<const uint32_t*>(data), static_cast<int>(width), static_cast<int>(height), true);
        return;
    }
    active->rgba.resize(size_t(width) * height);
    for (unsigned y = 0; y < height; ++y) {
        std::memcpy(active->rgba.data() + size_t(y) * width,
                    static_cast<const uint8_t*>(data) + y * pitch,
                    size_t(width) * sizeof(uint32_t));
    }
    active->output.present(active->rgba.data(), static_cast<int>(width), static_cast<int>(height), true);
}
size_t audio(const int16_t* samples, size_t frames) { if(active && !active->rewind.active()) active->output.audioWrite(samples,frames); return frames; }
// Asking for the size makes a whole state each time, and it is the same for the whole game.
size_t stateSize(Session& session) {
    if(!session.stateSize) session.stateSize=retro_serialize_size();
    return session.stateSize;
}
void poll() {}
int16_t input(unsigned player, unsigned device, unsigned, unsigned button) {
    return active && player<4 && device==RETRO_DEVICE_JOYPAD && button<16 && (active->buttons[player]&(1u<<button)) ? 1 : 0;
}
}
extern "C" void emucored_ecd_write_save(const char* path, const void* data, size_t size) {
    if (!active) return;
    auto& saved = active->saves[path];
    writeBytesIfChanged(path, data, size, saved.hash, saved.size, !active->output.paused);
}
#define JNI(name) extern "C" JNIEXPORT name JNICALL
JNI(jboolean) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeCheats(JNIEnv* env,jobject,jlong handle,jobjectArray formats,jobjectArray codes) {
    auto* session=reinterpret_cast<Session*>(handle);if(!session || session!=active)return false;
    std::vector<TypedCheatInput> inputs; if(!typedCheatInputs(env,formats,codes,inputs))return false;
    std::vector<std::string> staged;
    for(const auto& block:inputs)for(auto line:block.lines) {
        const char* pattern=block.format=="snes-game-genie"?"[0-9A-F]{4}-[0-9A-F]{4}":
            block.format=="snes-pro-action-replay"?"[0-9A-F]{8}":block.format=="snes-raw-address-value"?"[0-9A-F]{6}:[0-9A-F]{2}":nullptr;
        if(!pattern || !cheatLineMatches(line,pattern))return false;
        for(auto& ch:line){if(ch==':')ch='=';else ch=std::tolower(static_cast<unsigned char>(ch));}
        if(!emucored_ecd_valid_cheat(line.c_str()))return false;
        staged.push_back(std::move(line));
    }
    retro_cheat_reset(); unsigned index=0;
    for(const auto& line:staged)retro_cheat_set(index++,true,line.c_str());
    return true;
}
JNI(jlong) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeCreate(JNIEnv* env,jobject,jstring path,jstring directory,jobjectArray keys,jobjectArray values) {
    std::scoped_lock lock(ownership);
    if(active) return 0;
    auto rom=readBytes(utf(env,path)); if(rom.size()<32768) return 0;
    auto session=std::make_unique<Session>(); session->directory=utf(env,directory);
    session->romHash=hashBytes(rom.data(),rom.size());
    if (keys && values && env->GetArrayLength(keys) == env->GetArrayLength(values)) {
        const jsize count = env->GetArrayLength(keys);
        for (jsize i = 0; i < count; ++i) {
            auto key = static_cast<jstring>(env->GetObjectArrayElement(keys, i));
            auto value = static_cast<jstring>(env->GetObjectArrayElement(values, i));
            const bool ok = key && value && applyOptionValue(*session, utf(env, key), utf(env, value));
            if (key) env->DeleteLocalRef(key);
            if (value) env->DeleteLocalRef(value);
            if (!ok) return 0;
        }
    }
    active=session.get();
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll); retro_set_input_state(input); emucored_ecd_init();
    const auto source=utf(env,path);
    if(!emucored_ecd_load_game(source.c_str())) { emucored_ecd_deinit(); active=nullptr; return 0; }
    // The PPU type is chosen at power on, and a state is read by the type that is configured:
    // changing the option during the game would load states into the wrong one.
    session->fixed["ecd_ppu_fast"]=emucored_ecd_fast_mode("Hacks/PPU/Fast")?"ON":"OFF";
    // ecd turns the fast DSP off for games that hang with it; applying the options again undid that.
    if(session->options["ecd_dsp_fast"]=="ON" && !emucored_ecd_fast_mode("Hacks/DSP/Fast"))
        session->fixed["ecd_dsp_fast"]="OFF";
    session->optionsChanged=false;
    retro_cheat_reset();
    emucored_ecd_sync_audio_buffer();
    { retro_system_av_info info{}; retro_get_system_av_info(&info); session->output.guestRate=info.timing.fps; }
    session->output.initAudio(48000);
    return reinterpret_cast<jlong>(session.release());
}
JNI(void) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeDestroy(JNIEnv*,jobject,jlong handle) {
    std::scoped_lock lock(ownership);
    auto* session=reinterpret_cast<Session*>(handle); if(!session || session!=active) return;
    retro_cheat_reset(); retro_unload_game(); emucored_ecd_deinit(); active=nullptr; delete session;
}
JNI(jboolean) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeFrame(JNIEnv*,jobject,jlong handle) {
    if(reinterpret_cast<Session*>(handle)!=active || !active || !emucored_ecd_loaded()) return false;
    if(active->rewind.active()) {
        if(!active->rewind.step(active->rewindState)) return true;
        emucored_ecd_sync_audio_buffer();
        retro_unserialize(active->rewindState.data(),active->rewindState.size());
    }
    retro_run();
    active->rewind.capture([] {
        std::vector<uint8_t> state(stateSize(*active));
        if(state.empty() || !retro_serialize(state.data(),state.size())) state.clear();
        return state;
    });
    return true;
}
JNI(jdouble) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeRate(JNIEnv*,jobject,jlong handle) {
    if(reinterpret_cast<Session*>(handle)!=active || !active) return 60;
    retro_system_av_info info{}; retro_get_system_av_info(&info); return info.timing.fps;
}
// width << 32 | height of the last picture
JNI(jlong) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativePicture(JNIEnv*,jobject,jlong handle) {
    auto* s=reinterpret_cast<Session*>(handle);
    if(!s || s!=active || s->output.lastWidth<=0 || s->output.lastHeight<=0) return 0;
    return static_cast<jlong>(s->output.lastWidth) << 32 | static_cast<jlong>(s->output.lastHeight);
}
JNI(void) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeSurface(JNIEnv* env,jobject,jlong handle,jobject surface) {
    if(auto* s=reinterpret_cast<Session*>(handle); s && s==active) s->output.attach(env,surface);
}
JNI(void) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativePause(JNIEnv*,jobject,jlong handle,jboolean paused) {
    if(auto* s=reinterpret_cast<Session*>(handle); s && s==active) s->output.pause(paused);
}
JNI(void) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeButton(JNIEnv*,jobject,jlong handle,jint player,jint button,jboolean pressed) {
    auto* s=reinterpret_cast<Session*>(handle); if(!s || s!=active || player<0 || player>=4) return;
    // EngineButton enum A,B,X,Y,START,SELECT,L,R,...UP,DOWN,LEFT,RIGHT.
    constexpr int mapping[]={8,0,9,1,3,2,10,11,-1,-1,4,5,6,7};
    if(button<0 || button>=int(sizeof(mapping)/sizeof(mapping[0])) || mapping[button]<0) return;
    const auto bit=uint16_t(1u<<mapping[button]); if(pressed) s->buttons[player]|=bit; else s->buttons[player]&=~bit;
}
JNI(jboolean) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeStateFile(JNIEnv* env,jobject,jlong handle,jstring path,jboolean save) {
    auto* s=reinterpret_cast<Session*>(handle); if(!s || s!=active) return false;
    const auto file=utf(env,path);
    if(save) { const auto size=stateSize(*s); if(size==0 || size>64*1024*1024) return false;
        std::vector<uint8_t> bytes(size); return retro_serialize(bytes.data(),bytes.size()) && saveEnvelope(file,s->romHash,bytes); }
    auto bytes=loadEnvelope(file,s->romHash);
    if(bytes.empty()) return false;
    const auto size=stateSize(*s);
    std::vector<uint8_t> previous;
    if(size>0 && size<=64*1024*1024) {
        previous.resize(size);
        if(!retro_serialize(previous.data(),previous.size())) previous.clear();
    }
    emucored_ecd_sync_audio_buffer();
    if(retro_unserialize(bytes.data(),bytes.size())) {
        s->output.flushAudio();
        return true;
    }
    if(!previous.empty()) retro_unserialize(previous.data(),previous.size());
    return false;
}
JNI(void) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeFlushBattery(JNIEnv*,jobject,jlong handle) {
    auto* s=reinterpret_cast<Session*>(handle);
    if(s && s==active) emucored_ecd_save_sram();
}
namespace {
bool applyOptionValue(Session& s, const std::string& k, const std::string& v) {
    if(s.rewind.setOption(k,v)) return true;
    if(s.output.setOutputOption(k,v)) return true;
    if(k=="aspect_ratio") return s.output.setAspectOption(v);
    if(k=="audio_enabled" && (v=="true" || v=="false")) { s.output.muted=v=="false"; return true; }
    if(k=="video_filter" && (v=="nearest" || v=="linear")) { s.output.linear=v=="linear"; s.output.redrawPaused(); return true; }
    static const std::map<std::string,std::vector<std::string>> allowed={
        {"ecd_ppu_fast",{"ON","OFF"}},
        {"ecd_dsp_fast",{"ON","OFF"}},
        {"ecd_entropy",{"Low","High","None"}},
        {"ecd_blur_emulation",{"ON","OFF"}},
        {"ecd_ppu_no_sprite_limit",{"ON","OFF"}},
        {"ecd_ppu_show_overscan",{"ON","OFF"}},
        {"ecd_hotfixes",{"ON","OFF"}},
        {"ecd_mode7_scale",{"1x","2x","3x","4x","5x","6x","7x","8x","9x","10x"}},
        {"ecd_cpu_fastmath",{"ON","OFF"}},
        {"ecd_ppu_deinterlace",{"ON","OFF"}},
        {"ecd_ppu_no_vram_blocking",{"ON","OFF"}},
        {"ecd_mode7_perspective",{"ON","OFF"}},
        {"ecd_mode7_supersample",{"ON","OFF"}},
        {"ecd_mode7_mosaic",{"ON","OFF"}},
        {"ecd_dsp_cubic",{"ON","OFF"}},
        {"ecd_dsp_echo_shadow",{"ON","OFF"}},
        {"ecd_coprocessor_delayed_sync",{"ON","OFF"}},
        {"ecd_coprocessor_prefer_hle",{"ON","OFF"}},
        {"ecd_cpu_overclock",{"10","20","30","40","50","60","70","80","90","100","110","120","130","140","150","160","170","180","190","200","210","220","230","240","250","260","270","280","290","300","310","320","330","340","350","360","370","380","390","400"}},
        {"ecd_sa1_overclock",{"10","20","30","40","50","60","70","80","90","100","110","120","130","140","150","160","170","180","190","200","210","220","230","240","250","260","270","280","290","300","310","320","330","340","350","360","370","380","390","400"}},
        {"ecd_sfx_overclock",{"10","20","30","40","50","60","70","80","90","100","110","120","130","140","150","160","170","180","190","200","210","220","230","240","250","260","270","280","290","300","310","320","330","340","350","360","370","380","390","400","410","420","430","440","450","460","470","480","490","500","510","520","530","540","550","560","570","580","590","600","610","620","630","640","650","660","670","680","690","700","710","720","730","740","750","760","770","780","790","800"}},
        {"ecd_run_ahead_frames",{"OFF","1","2","3","4"}},
        {"ecd_video_filter",{"None","NTSC (RF)","NTSC (Composite)","NTSC (S-Video)","NTSC (RGB)"}}};
    auto found=allowed.find(k); if(found==allowed.end() || std::find(found->second.begin(),found->second.end(),v)==found->second.end()) return false;
    s.options[k]=v; s.optionsChanged=true; return true;
}
}
JNI(jboolean) Java_com_sbro_emucored_core_snes_EcdSnesSessionEngine_nativeOption(JNIEnv* env,jobject,jlong handle,jstring key,jstring value) {
    auto* s=reinterpret_cast<Session*>(handle); if(!s || s!=active) return false;
    return applyOptionValue(*s, utf(env,key), utf(env,value));
}
