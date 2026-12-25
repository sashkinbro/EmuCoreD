// SPDX-License-Identifier: GPL-3.0-or-later
#include "android_output.h"
#include "libretro.h"
#include <GLES3/gl3.h>
#include <android/log.h>
#include <chrono>
#include <cstdarg>
#include <dlfcn.h>
#include <fcntl.h>
#include <map>
#include <memory>
#include <mutex>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// The loader reports success even when the state was rejected; this is the core's own result.
extern "C" int retro_savestate_result;
// bridge/shader_storage.cpp, linked into the core.
extern "C" void retro_emucored_save_shaders();

namespace {
struct MappedFile {
    uint8_t* data = nullptr;
    size_t size = 0;
    explicit MappedFile(const std::string& path) {
        const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return;
        struct stat info{};
        if (fstat(fd, &info) == 0 && info.st_size > 0 && info.st_size <= 64 * 1024 * 1024) {
            // Private and writable: the core takes a const pointer, but nothing it does may reach the file.
            void* view = mmap(nullptr, info.st_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_POPULATE, fd, 0);
            if (view != MAP_FAILED) { data = static_cast<uint8_t*>(view); size = info.st_size; }
        }
        ::close(fd);
    }
    ~MappedFile() { if (data) munmap(data, size); }
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
};

struct Session {
    AndroidOutput audio;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config{};
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface pbuffer = EGL_NO_SURFACE, window_surface = EGL_NO_SURFACE;
    ANativeWindow* window = nullptr;
    GLuint framebuffer = 0, color = 0, depth = 0;
    int width = 640, height = 480;
    retro_hw_render_callback hw{};
    retro_system_av_info av{};
    std::map<std::string, std::string> options;
    std::string path, directory;
    uint64_t rom_hash = 0;
    uint64_t save_hash = 0;
    size_t save_size = 0;
    uint16_t buttons[4]{};
    int16_t axes[4][2][2]{};
    bool initialized = false, loaded = false, context_ready = false, options_changed = false;
    bool battery_ready = false;  // the save on disk was read, so it may be replaced
    bool started = false;        // states work only after the first frame
    double aspect = 4.0 / 3.0;
    uint16_t motors[4][2]{};     // strength per player, strong and weak
    bool motors_changed = false;
    std::chrono::steady_clock::time_point shaders_saved{};

    EGLSurface currentSurface() const { return window_surface == EGL_NO_SURFACE ? pbuffer : window_surface; }
    bool makeCurrent() const {
        const EGLSurface target = currentSurface();
        if (display == EGL_NO_DISPLAY || context == EGL_NO_CONTEXT || target == EGL_NO_SURFACE)
            return false;
        if (eglGetCurrentContext() == context && eglGetCurrentSurface(EGL_DRAW) == target)
            return true;
        return eglMakeCurrent(display, target, target, context);
    }
    bool initializeGraphics() {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) return false;
        const EGLint attributes[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT | EGL_WINDOW_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8, EGL_NONE};  // the frame is drawn, depth included, in our own framebuffer
        EGLint count = 0;
        if (!eglChooseConfig(display, attributes, &config, 1, &count) || !count) return false;
        const EGLint surface_attributes[] = {EGL_WIDTH, 640, EGL_HEIGHT, 480, EGL_NONE};
        const EGLint context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        pbuffer = eglCreatePbufferSurface(display, config, surface_attributes);
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attributes);
        return makeCurrent();
    }
    bool initializeFramebuffer() {
        if (!makeCurrent()) return false;
        if (!color) glGenTextures(1, &color);
        glBindTexture(GL_TEXTURE_2D, color);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        if (!depth) glGenRenderbuffers(1, &depth);
        glBindRenderbuffer(GL_RENDERBUFFER, depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
        if (!framebuffer) glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    bool resizeFramebuffer(int newWidth, int newHeight) {
        newWidth = std::clamp(newWidth, 1, 4096);
        newHeight = std::clamp(newHeight, 1, 4096);
        if (newWidth == width && newHeight == height && framebuffer != 0) return true;
        width = newWidth;
        height = newHeight;
        if (!makeCurrent()) return false;
        GLint prevTex = 0, prevRb = 0, prevFb = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &prevRb);
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFb);
        glBindTexture(GL_TEXTURE_2D, color);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindRenderbuffer(GL_RENDERBUFFER, depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex));
        glBindRenderbuffer(GL_RENDERBUFFER, static_cast<GLuint>(prevRb));
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFb));
        return ok;
    }
    void attach(JNIEnv* env, jobject surface) {
        if (display == EGL_NO_DISPLAY) return;
        eglMakeCurrent(display, pbuffer, pbuffer, context);
        if (window_surface != EGL_NO_SURFACE) eglDestroySurface(display, window_surface);
        if (window) ANativeWindow_release(window);
        window_surface = EGL_NO_SURFACE; window = nullptr;
        audio.frameRateHint.forget();
        if (surface) {
            window = ANativeWindow_fromSurface(env, surface);
            if (window) {
                EGLint format = 0;
                if (eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &format) &&
                    ANativeWindow_setBuffersGeometry(window, 0, 0, format) == 0)
                    window_surface = eglCreateWindowSurface(display, config, window, nullptr);
                if (window_surface == EGL_NO_SURFACE) {
                    ANativeWindow_release(window);
                    window = nullptr;
                }
            }
        }
        if (makeCurrent()) eglSwapInterval(display, 0);
        redrawPaused();
    }
    /** Behind the open menu the game stands still: a new window or look needs its last picture again. */
    void redrawPaused() {
        if (audio.paused && last_width && last_height) present(last_width, last_height);
    }
    unsigned last_width = 0, last_height = 0;
    void present(unsigned frameWidth, unsigned frameHeight) {
        last_width = frameWidth;
        last_height = frameHeight;
        if (window_surface == EGL_NO_SURFACE || !audio.presentDue() || !makeCurrent()) return;
        audio.guestRate = av.timing.fps;
        audio.syncFrameRate(window);
        EGLint screen_width = 0, screen_height = 0;
        eglQuerySurface(display, window_surface, EGL_WIDTH, &screen_width);
        eglQuerySurface(display, window_surface, EGL_HEIGHT, &screen_height);
        if (screen_width <= 0 || screen_height <= 0) return;
        const int src_width = std::clamp<int>(static_cast<int>(frameWidth), 1, width);
        const int src_height = std::clamp<int>(static_cast<int>(frameHeight), 1, height);
        const auto viewport = displayViewport(screen_width, screen_height, aspect);
        if (viewport.width <= 0 || viewport.height <= 0) return;

        GLboolean scissor_was_enabled = glIsEnabled(GL_SCISSOR_TEST);
        GLint prev_viewport[4]{};
        GLfloat prev_clear[4]{};
        GLint prev_draw_fb = 0, prev_read_fb = 0;
        glGetIntegerv(GL_VIEWPORT, prev_viewport);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, prev_clear);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw_fb);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read_fb);

        if (scissor_was_enabled) glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glViewport(0, 0, screen_width, screen_height);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        glBlitFramebuffer(0, 0, src_width, src_height, viewport.x, viewport.y,
            viewport.x + viewport.width, viewport.y + viewport.height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        eglSwapBuffers(display, window_surface);

        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(prev_draw_fb));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(prev_read_fb));
        glViewport(prev_viewport[0], prev_viewport[1], prev_viewport[2], prev_viewport[3]);
        glClearColor(prev_clear[0], prev_clear[1], prev_clear[2], prev_clear[3]);
        if (scissor_was_enabled) glEnable(GL_SCISSOR_TEST);
    }
    void flushSave() {
        if (!loaded || !battery_ready) return;
        void* ram = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
        const size_t size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
        if (ram && size && size <= 16 * 1024 * 1024)
            writeBytesIfChanged(directory + "/battery.srm", ram, size, save_hash, save_size, !audio.paused);
    }
    void close() {
        audio.pause(true);
        makeCurrent();
        if (loaded) {
            flushSave();
            if (context_ready && hw.context_destroy) hw.context_destroy();
            retro_unload_game(); loaded = false;
        }
        if (initialized) { retro_deinit(); initialized = false; }
        if (display != EGL_NO_DISPLAY) {
            if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
            if (depth) glDeleteRenderbuffers(1, &depth);
            if (color) glDeleteTextures(1, &color);
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (window_surface != EGL_NO_SURFACE) eglDestroySurface(display, window_surface);
            if (pbuffer != EGL_NO_SURFACE) eglDestroySurface(display, pbuffer);
            if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
        }
        if (window) {
            ANativeWindow_release(window);
            window = nullptr;
        }
    }
};
Session* active = nullptr;
std::mutex ownership;

// 1x to 10x of the 320x240 picture of the console
bool isRenderSize(const std::string& value) {
    for (int scale = 1; scale <= 10; ++scale)
        if (value == std::to_string(320 * scale) + "x" + std::to_string(240 * scale)) return true;
    return false;
}

bool applyOption(Session& session, const std::string& key, const std::string& value, bool boot) {
    if (session.audio.setOutputOption(key, value)) return true;
    if (key == "audio_enabled" && (value == "true" || value == "false")) {
        session.audio.muted = value == "false"; return true;
    }
    if (key == "aspect_ratio" && (value == "auto" || value == "4:3" || value == "16:9")) {
        session.aspect = value == "16:9" ? 16.0 / 9.0 : 4.0 / 3.0; session.redrawPaused(); return true;
    }
    std::string upstream, setting;
    if (key == "n64_resolution" && isRenderSize(value)) {
        upstream = "ecd-43screensize"; setting = value;
    } else if (key == "cpu_backend" && (value == "jit" || value == "cached_interpreter" || value == "interpreter")) {
        upstream = "ecd-cpucore";
        setting = value == "jit" ? "dynamic_recompiler" : value == "interpreter" ? "pure_interpreter" : value;
    } else if (key == "n64_rsp" && (value == "hle" || value == "parallel" || value == "cxd4")) {
        upstream = "ecd-rsp-plugin"; setting = value;
    } else if (key == "n64_pak" && (value == "memory" || value == "rumble")) {
        if (boot) for (const char* player : {"1", "2", "3", "4"})
            session.options[std::string("ecd-pak") + player] = value;
        return true;
    } else if (key == "n64_framebuffer" && (value == "true" || value == "false")) {
        upstream = "ecd-EnableFBEmulation"; setting = value == "true" ? "True" : "False";
    } else return false;
    // These options require a guest restart; do not change the active GPU or CPU mid-frame.
    if (boot) session.options[upstream] = setting;
    return true;
}

void logMessage(retro_log_level level, const char* format, ...) {
#if EMUCORED_DIAGNOSTICS
    va_list args; va_start(args, format);
    __android_log_vprint(level == RETRO_LOG_ERROR ? ANDROID_LOG_ERROR : ANDROID_LOG_DEBUG,
                         "EmuCoreN64", format, args);
    va_end(args);
#else
    (void)level;
    (void)format;
#endif
}
uintptr_t currentFramebuffer() { return active ? active->framebuffer : 0; }
retro_proc_address_t getProc(const char* name) {
    auto address = eglGetProcAddress(name);
    return address ? reinterpret_cast<retro_proc_address_t>(address)
                   : reinterpret_cast<retro_proc_address_t>(dlsym(RTLD_DEFAULT, name));
}
// Called while a frame runs; the frontend collects the change after it.
bool setRumble(unsigned player, retro_rumble_effect effect, uint16_t strength) {
    if (!active || player >= 4) return false;
    uint16_t& motor = active->motors[player][effect == RETRO_RUMBLE_WEAK ? 1 : 0];
    if (motor != strength) { motor = strength; active->motors_changed = true; }
    return true;
}
bool environment(unsigned command, void* data) {
    if (!active) return false;
    switch (command) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *static_cast<const char**>(data) = active->directory.c_str(); return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        static_cast<retro_log_callback*>(data)->log = logMessage; return true;
    case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
        static_cast<retro_rumble_interface*>(data)->set_rumble_state = setRumble; return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        *static_cast<unsigned*>(data) = 0; return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES: {
        auto* variables = static_cast<const retro_variable*>(data);
        for (; variables && variables->key; ++variables) {
            std::string value = variables->value ? variables->value : "";
            const auto semicolon = value.find(';');
            if (semicolon != std::string::npos) value = value.substr(semicolon + 1);
            const auto first = value.find_first_not_of(' ');
            if (first != std::string::npos) value = value.substr(first);
            active->options.emplace(variables->key, value.substr(0, value.find('|')));
        }
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* variable = static_cast<retro_variable*>(data);
        auto found = active->options.find(variable->key);
        if (found == active->options.end()) return false;
        variable->value = found->second.c_str(); return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *static_cast<bool*>(data) = active->options_changed; active->options_changed = false; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *static_cast<bool*>(data) = true; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
        const auto* info = static_cast<const retro_system_av_info*>(data);
        if (!info) return false;
        active->av = *info;
        active->resizeFramebuffer(info->geometry.base_width, info->geometry.base_height);
        return true;
    }
    case RETRO_ENVIRONMENT_SET_GEOMETRY: {
        const auto* geom = static_cast<const retro_game_geometry*>(data);
        if (!geom) return false;
        active->av.geometry = *geom;
        active->resizeFramebuffer(geom->base_width, geom->base_height);
        return true;
    }
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
        auto* callback = static_cast<retro_hw_render_callback*>(data);
        if (callback->context_type != RETRO_HW_CONTEXT_OPENGLES3 &&
            callback->context_type != RETRO_HW_CONTEXT_OPENGLES_VERSION) return false;
        callback->get_current_framebuffer = currentFramebuffer;
        callback->get_proc_address = getProc;
        active->hw = *callback; return true;
    }
    default: return false;
    }
}
void video(const void* data, unsigned width, unsigned height, size_t) {
    if (active && data == RETRO_HW_FRAME_BUFFER_VALID && width && height) active->present(width, height);
}
size_t audio(const int16_t* samples, size_t frames) {
    if (active && samples && frames <= 65536) active->audio.audioWrite(samples, static_cast<int>(frames));
    return frames;
}
void poll() {}
int16_t input(unsigned player, unsigned device, unsigned index, unsigned id) {
    if (!active || player >= 4) return 0;
    if (device == RETRO_DEVICE_JOYPAD && id == RETRO_DEVICE_ID_JOYPAD_MASK)
        return static_cast<int16_t>(active->buttons[player]);
    if (device == RETRO_DEVICE_JOYPAD && id < 16) return (active->buttons[player] & (1u << id)) ? 1 : 0;
    if (device == RETRO_DEVICE_ANALOG && index < 2 && id < 2) return active->axes[player][index][id];
    return 0;
}
}

#define JNI(type) extern "C" JNIEXPORT type JNICALL
JNI(jlong) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeCreate(JNIEnv* env, jobject, jstring path, jstring directory, jobjectArray keys, jobjectArray values) {
    std::scoped_lock lock(ownership);
    if (active) return 0;
    auto session = std::make_unique<Session>();
    session->path = utf(env, path); session->directory = utf(env, directory);
    // The frontend's button assignments use the independent C-button layout.
    session->options["ecd-alt-map"] = "True";
    // The app applies its own adjustable dead zone; the core's 15% came on top of it.
    session->options["ecd-astick-deadzone"] = "0";
    session->options["ecd-EnableShadersStorage"] = "True";
    session->options["ecd-HybridFilter"] = "False";
    if (!keys || !values || env->GetArrayLength(keys) != env->GetArrayLength(values)) return 0;
    for (jsize index = 0; index < env->GetArrayLength(keys); ++index) {
        auto key = static_cast<jstring>(env->GetObjectArrayElement(keys, index));
        auto value = static_cast<jstring>(env->GetObjectArrayElement(values, index));
        const bool valid = key && value && applyOption(*session, utf(env, key), utf(env, value), true);
        if (key) env->DeleteLocalRef(key);
        if (value) env->DeleteLocalRef(value);
        if (!valid) return 0;
    }
    // The core makes its own copy, so the file is only mapped while it is being loaded.
    const MappedFile rom(session->path);
    if (rom.size < 4096 || !session->initializeGraphics()) { session->close(); return 0; }
    session->rom_hash = hashBytes(rom.data, rom.size);
    active = session.get();
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll); retro_set_input_state(input); retro_init(); session->initialized = true;
    retro_game_info game{session->path.c_str(), rom.data, rom.size, nullptr};
    if (!retro_load_game(&game) || !session->hw.context_reset) {
        session->close(); active = nullptr; return 0;
    }
    session->loaded = true;
    retro_get_system_av_info(&session->av);
    session->width = std::clamp<int>(session->av.geometry.base_width, 1, 4096);
    session->height = std::clamp<int>(session->av.geometry.base_height, 1, 4096);
    if (!session->initializeFramebuffer()) { session->close(); active = nullptr; return 0; }
    session->hw.context_reset(); session->context_ready = true;
    const auto battery_path = session->directory + "/battery.srm";
    auto battery = readBytes(battery_path);
    auto* ram = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    const size_t ram_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (ram && battery.size() == ram_size) {
        std::memcpy(ram, battery.data(), ram_size);
        session->save_hash = hashBytes(battery.data(), ram_size);
        session->save_size = ram_size;
        session->battery_ready = true;
    } else {
        // Damaged or from another emulator: keep it, or the first flush would replace it.
        session->battery_ready = access(battery_path.c_str(), F_OK) != 0 || setAside(battery_path, "bad");
    }
    const int rate = static_cast<int>(session->av.timing.sample_rate);
    if (rate < 8000 || rate > 192000) {
        session->close(); active = nullptr; return 0;
    }
    session->audio.setInputSampleRate(rate);
    session->audio.initAudio(48000, 2);
    return reinterpret_cast<jlong>(session.release());
}
JNI(void) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeDestroy(JNIEnv*, jobject, jlong handle) {
    std::scoped_lock lock(ownership);
    auto* session = reinterpret_cast<Session*>(handle);
    if (!session || session != active) return;
    session->close(); active = nullptr; delete session;
}
JNI(jboolean) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeFrame(JNIEnv*, jobject, jlong handle) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (!session || session != active || !session->makeCurrent()) return false;
    retro_run(); session->started = true; return true;
}
// Motor strength of the four players, one byte each, or -1 when nothing changed since the last call.
JNI(jlong) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeRumble(JNIEnv*, jobject, jlong handle) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (!session || session != active || !session->motors_changed) return -1;
    session->motors_changed = false;
    jlong packed = 0;
    for (int player = 0; player < 4; ++player)
        packed |= static_cast<jlong>(std::max(session->motors[player][0], session->motors[player][1]) >> 8) << (player * 8);
    return packed;
}
JNI(jdouble) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeRate(JNIEnv*, jobject, jlong handle) {
    auto* session = reinterpret_cast<Session*>(handle);
    return session && session == active ? session->av.timing.fps : 60.0;
}
// width << 32 | height of the last picture
JNI(jlong) Java_com_sbro_emucored_core_n64_EcdN64Native_nativePicture(JNIEnv*, jobject, jlong handle) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (!session || session != active) return 0;
    return static_cast<jlong>(session->last_width) << 32 | static_cast<jlong>(session->last_height);
}
JNI(void) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeSurface(JNIEnv* env, jobject, jlong handle, jobject surface) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (session && session == active) session->attach(env, surface);
}
JNI(void) Java_com_sbro_emucored_core_n64_EcdN64Native_nativePause(JNIEnv*, jobject, jlong handle, jboolean paused) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (!session || session != active) return;
    session->audio.pause(paused);
    // The system may end a paused app without a word. Not at every opening of the menu, though: the
    // whole file is written again each time.
    const auto now = std::chrono::steady_clock::now();
    if (paused && session->started && now - session->shaders_saved > std::chrono::minutes(1) && session->makeCurrent()) {
        retro_emucored_save_shaders();
        session->shaders_saved = now;
    }
}
JNI(void) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeButton(JNIEnv*, jobject, jlong handle, jint player, jint button, jboolean pressed) {
    auto* session = reinterpret_cast<Session*>(handle);
    // EngineButton order. The N64 has no Select, so it gives gamepads the C-left button (10),
    // the only one that could not be assigned; R2 is C-right (11).
    constexpr int mapping[] = {0, 1, 9, 8, 3, 10, 2, 13, 12, 11, 4, 5, 6, 7, 12};
    if (!session || session != active || player < 0 || player >= 4 || button < 0 || button >= 15 || mapping[button] < 0) return;
    const uint16_t bit = 1u << mapping[button];
    if (pressed) session->buttons[player] |= bit; else session->buttons[player] &= ~bit;
}
JNI(void) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeAnalog(JNIEnv*, jobject, jlong handle, jint player, jfloat x, jfloat y, jboolean secondary) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (!session || session != active || player < 0 || player >= 4) return;
    const int index = secondary ? 1 : 0;
    session->axes[player][index][0] = static_cast<int16_t>(std::clamp(x, -1.0f, 1.0f) * 32767);
    session->axes[player][index][1] = static_cast<int16_t>(-std::clamp(y, -1.0f, 1.0f) * 32767);
}
JNI(jboolean) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeStateFile(JNIEnv* env, jobject, jlong handle, jstring path, jboolean save) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (!session || session != active || !session->makeCurrent()) return false;
    const auto file = utf(env, path);
    if (!session->started) {
        const bool muted = session->audio.muted;
        session->audio.muted = true;
        retro_run();
        session->audio.muted = muted;
        session->started = true;
    }
    if (save) {
        const size_t size = retro_serialize_size();
        if (!size || size > 64 * 1024 * 1024) return false;
        std::vector<uint8_t> state(size);
        return retro_serialize(state.data(), state.size()) && saveEnvelope(file, session->rom_hash, state);
    }
    const auto state = loadEnvelope(file, session->rom_hash);
    if (state.empty()) return false;
    const size_t size = retro_serialize_size();
    std::vector<uint8_t> previous;
    if (size > 0 && size <= 64 * 1024 * 1024) {
        previous.resize(size);
        if (!retro_serialize(previous.data(), previous.size())) previous.clear();
    }
    if (retro_unserialize(state.data(), state.size()) && retro_savestate_result) {
        session->audio.flushAudio();
        return true;
    }
    if (!previous.empty()) retro_unserialize(previous.data(), previous.size());
    return false;
}
JNI(void) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeFlushSave(JNIEnv*, jobject, jlong handle) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (session && session == active) session->flushSave();
}
JNI(jboolean) Java_com_sbro_emucored_core_n64_EcdN64Native_nativeOption(JNIEnv* env, jobject, jlong handle, jstring key, jstring value) {
    auto* session = reinterpret_cast<Session*>(handle);
    if (!session || session != active) return false;
    return applyOption(*session, utf(env, key), utf(env, value), false);
}
