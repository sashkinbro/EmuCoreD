// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <aaudio/AAudio.h>
#include <algorithm>
#include <android/native_window_jni.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <jni.h>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>
#include "audio_reserve.h"
#include "display_geometry.h"
#include "frame_rate_hint.h"
static bool writeBytes(const std::string &path, const void *bytes, size_t size);
// Writes battery saves off the frame thread: fsync can take 100 ms, which skips frames
// and breaks the sound. Every AndroidOutput waits for it before it goes away.
class SaveWriter {
public:
  static SaveWriter &get() {
    static auto *writer = new SaveWriter; // never destroyed: its thread lives as long as the process
    return *writer;
  }
  void submit(const std::string &path, const void *bytes, size_t size) {
    auto *data = static_cast<const uint8_t *>(bytes);
    std::lock_guard<std::mutex> lock(mutex);
    pending[path].assign(data, data + size); // a newer save replaces a waiting one
    if (!started) {
      started = true;
      std::thread([this] { run(); }).detach();
    }
    changed.notify_all();
  }
  void drain() {
    std::unique_lock<std::mutex> lock(mutex);
    changed.wait(lock, [this] { return pending.empty() && !busy; });
  }
  bool hasFailed(const std::string &path) {
    std::lock_guard<std::mutex> lock(mutex);
    return failed.count(path) != 0;
  }
  bool takeFailure(const std::string &path) {
    std::lock_guard<std::mutex> lock(mutex);
    return failed.erase(path) != 0;
  }

private:
  void run() {
    std::unique_lock<std::mutex> lock(mutex);
    for (;;) {
      changed.wait(lock, [this] { return !pending.empty(); });
      auto next = pending.extract(pending.begin());
      busy = true;
      lock.unlock();
      const bool ok = writeBytes(next.key(), next.mapped().data(), next.mapped().size());
      lock.lock();
      if (!ok) failed.insert(next.key());
      busy = false;
      changed.notify_all();
    }
  }
  std::mutex mutex;
  std::condition_variable changed;
  std::map<std::string, std::vector<uint8_t>> pending;
  std::set<std::string> failed;
  bool busy = false, started = false;
};
struct AndroidOutput {
  using Clock = std::chrono::steady_clock;
  static constexpr auto retryDelay = std::chrono::seconds(1);
  Clock::time_point nextAudioAttempt{}, nextGraphicsAttempt{}, lastPresent{};
  double guestRate = 0, speed = 1; // frames per second of the console, and fast forward
  double pace = 1;                 // how much faster it runs to follow the display
  bool paused = false;
  emucored::WindowFrameRate frameRateHint;
  /** Options of this output rather than of a core: sent by the app when the speed changes. */
  bool setOutputOption(const std::string &key, const std::string &value) {
    const double parsed = std::strtod(value.c_str(), nullptr);
    if (key == "output_pace") {
      if (!(parsed >= 0.95 && parsed <= 1.05)) return false;
      pace = parsed;
      return true;
    }
    if (key != "output_speed") return false;
    if (!(parsed >= 0.1 && parsed <= 8)) return false;
    speed = parsed;
    return true;
  }
  void syncFrameRate(ANativeWindow *target) {
    frameRateHint.sync(target, speed == 1 ? guestRate : 0);
  }
  /** Fast forward makes more frames than the display can show; drawing them all only wastes power. */
  bool presentDue() {
    const auto now = Clock::now();
    if (speed > 1 && now - lastPresent < std::chrono::milliseconds(8)) return false;
    lastPresent = now;
    return true;
  }
  ANativeWindow *window = nullptr;
  AAudioStream *audio = nullptr;
  EGLDisplay display = EGL_NO_DISPLAY;
  EGLSurface surface = EGL_NO_SURFACE;
  EGLContext context = EGL_NO_CONTEXT;
  EGLConfig config{};
  bool displayInitialized = false;
  static constexpr int kTextureCount = 2;
  GLuint program = 0, vbo = 0;
  GLuint textures[kTextureCount]{0, 0};
  GLint uBgra = -1, uImage = -1;
  int texIndex = 0;
  int texWidths[kTextureCount]{0, 0};
  int texHeights[kTextureCount]{0, 0};
  int texLinear[kTextureCount]{-1, -1};
  bool muted = false, linear = false;
  double defaultAspect = 0, displayAspect = 0;
  bool setAspectOption(const std::string& value) {
    if (value == "auto") displayAspect = 0;
    else if (value == "pixel") displayAspect = -1;
    else if (value == "4:3") displayAspect = 4.0 / 3;
    else if (value == "16:9") displayAspect = 16.0 / 9;
    else return false;
    redrawPaused();
    return true;
  }
  static constexpr uint32_t audioCapacity = 16384;
  int audioChannels = 2;
  int audioRate = 48000;
  int inputSampleRate = 0;
  double resamplePhase = 0.0;
  int16_t prevSample[2]{0, 0};
  bool hasPrevSample = false;
  int16_t audioQueue[audioCapacity * 2]{};
  int16_t audioLastSample[2]{0, 0};
  std::atomic<uint32_t> audioRead{0}, audioWritten{0};
  std::atomic<uint32_t> audioFlushGen{0}, audioDiscardUntil{0};
  uint32_t audioFlushSeen = 0;
  std::atomic<uint32_t> audioRanDry{0};
  bool audioDry = true; // the callback's own: a gap is counted when it begins
  emucored::AudioReserve audioReserve;
  emucored::BurstBuffer audioBuffer;
  Clock::time_point lastAudioWrite{};
  static aaudio_data_callback_result_t
  audioCallback(AAudioStream *, void *user, void *buffer, int32_t count) {
    auto *s = (AndroidOutput *)user;
    auto *out = (int16_t *)buffer;
    const int channels = std::clamp(s->audioChannels, 1, 2);
    const uint32_t gen = s->audioFlushGen.load(std::memory_order_acquire);
    uint32_t r = s->audioRead.load(std::memory_order_relaxed);
    const uint32_t w = s->audioWritten.load(std::memory_order_acquire);
    if (gen != s->audioFlushSeen) {
      s->audioFlushSeen = gen;
      s->audioLastSample[0] = 0;
      s->audioLastSample[1] = 0;
      const uint32_t discardUntil = s->audioDiscardUntil.load(std::memory_order_acquire);
      const uint32_t toDiscard = discardUntil - r;
      const uint32_t avail = w - r;
      r = (toDiscard <= avail) ? (r + toDiscard) : w;
      s->audioRead.store(r, std::memory_order_release);
    }
    uint32_t n = std::min<uint32_t>(count, w - r);
    for (uint32_t i = 0; i < n; i++) {
      for (int c = 0; c < channels; c++) {
        const int16_t sample = s->audioQueue[((r + i) % audioCapacity) * channels + c];
        out[i * channels + c] = sample;
        s->audioLastSample[c] = sample;
      }
    }
    const bool dry = n < static_cast<uint32_t>(count);
    if (dry && !s->audioDry) s->audioRanDry.fetch_add(1, std::memory_order_release);
    s->audioDry = dry;
    // Smooth exponential decay on underrun to avoid audible clicks/pops.
    for (uint32_t i = n; i < static_cast<uint32_t>(count); i++) {
      for (int c = 0; c < channels; c++) {
        s->audioLastSample[c] = static_cast<int16_t>((s->audioLastSample[c] * 240) / 256);
        out[i * channels + c] = s->audioLastSample[c];
      }
    }
    s->audioRead.store(r + n, std::memory_order_release);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }

  ~AndroidOutput() {
    SaveWriter::get().drain();
    detach();
    if (audio)
      AAudioStream_close(audio);
  }
  void resetGraphics() {
    if (displayInitialized) {
      if (context != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE &&
          (eglGetCurrentContext() != context || eglGetCurrentSurface(EGL_DRAW) != surface)) {
        eglMakeCurrent(display, surface, surface, context);
      }
      if (eglGetCurrentContext() == context) {
        if (vbo) glDeleteBuffers(1, &vbo);
        for (int i = 0; i < kTextureCount; ++i) {
          if (textures[i]) glDeleteTextures(1, &textures[i]);
        }
        if (program) glDeleteProgram(program);
      }
      eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
      if (surface != EGL_NO_SURFACE)
        eglDestroySurface(display, surface);
      if (context != EGL_NO_CONTEXT)
        eglDestroyContext(display, context);
    }
    display = EGL_NO_DISPLAY;
    surface = EGL_NO_SURFACE;
    context = EGL_NO_CONTEXT;
    displayInitialized = false;
    program = vbo = 0;
    for (int i = 0; i < kTextureCount; ++i) {
      textures[i] = 0;
      texWidths[i] = texHeights[i] = 0;
      texLinear[i] = -1;
    }
    texIndex = 0;
    uBgra = uImage = -1;
  }
  void detach() {
    resetGraphics();
    releaseWindow();
  }
  // The program and textures outlive the surface: a turn of the screen or a trip to another app
  // gives a new one, and compiling everything again would delay its first frame.
  void releaseSurface() {
    if (surface == EGL_NO_SURFACE) return;
    if (eglGetCurrentContext() == context)
      eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(display, surface);
    surface = EGL_NO_SURFACE;
  }
  void releaseWindow() {
    if (window)
      ANativeWindow_release(window);
    window = nullptr;
    frameRateHint.forget();
    nextGraphicsAttempt = {};
  }
  void attach(JNIEnv *e, jobject s) {
    ANativeWindow *next = s ? ANativeWindow_fromSurface(e, s) : nullptr;
    if (next == window) {
      if (next)
        ANativeWindow_release(next);
    } else {
      releaseSurface();
      releaseWindow();
      window = next;
    }
    redrawPaused();
  }
  /** Behind the open menu the game stands still: a new window or look needs its last picture again. */
  void redrawPaused() {
    if (paused) present(lastPixels, lastWidth, lastHeight, lastBgra);
  }
  void setInputSampleRate(int rate) {
    if (rate > 0 && rate != inputSampleRate) {
      inputSampleRate = rate;
    }
  }
  void flushAudio() {
    const uint32_t w = audioWritten.load(std::memory_order_acquire);
    audioDiscardUntil.store(w, std::memory_order_release);
    audioFlushGen.fetch_add(1, std::memory_order_release);
    resamplePhase = 0.0;
    hasPrevSample = false;
    prevSample[0] = 0;
    prevSample[1] = 0;
    if (audio) {
      const aaudio_stream_state_t state = AAudioStream_getState(audio);
      if (state == AAUDIO_STREAM_STATE_PAUSED || state == AAUDIO_STREAM_STATE_STOPPED) {
        AAudioStream_requestFlush(audio);
      }
    }
  }
  bool initAudio(int rate, int channels = 2) {
    if (audio) {
      AAudioStream_close(audio);
      audio = nullptr;
    }
    audioChannels = std::clamp(channels, 1, 2);
    audioRate = rate > 0 ? rate : 48000;
    if (inputSampleRate <= 0)
      inputSampleRate = audioRate;
    audioRead.store(0, std::memory_order_relaxed);
    audioWritten.store(0, std::memory_order_relaxed);
    audioFlushGen.store(0, std::memory_order_relaxed);
    audioDiscardUntil.store(0, std::memory_order_relaxed);
    audioFlushSeen = 0;
    audioLastSample[0] = 0;
    audioLastSample[1] = 0;
    resamplePhase = 0.0;
    hasPrevSample = false;
    prevSample[0] = 0;
    prevSample[1] = 0;
    AAudioStreamBuilder *b = nullptr;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK)
      return false;
    AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setSampleRate(b, audioRate);
    AAudioStreamBuilder_setChannelCount(b, audioChannels);
    if (auto *setUsage = reinterpret_cast<void (*)(AAudioStreamBuilder *, int32_t)>(
            dlsym(RTLD_DEFAULT, "AAudioStreamBuilder_setUsage"))) {
      setUsage(b, 14 /* AAUDIO_USAGE_GAME */);
    }
    AAudioStreamBuilder_setPerformanceMode(b,
                                           AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(b, audioCallback, this);
    auto r = AAudioStreamBuilder_openStream(b, &audio);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK || !audio) {
      audio = nullptr;
      return false;
    }
    const int32_t actualRate = AAudioStream_getSampleRate(audio);
    if (actualRate > 0)
      audioRate = actualRate;
    const int32_t burst = AAudioStream_getFramesPerBurst(audio);
    const int32_t cap = AAudioStream_getBufferCapacityInFrames(audio);
    if (burst > 0 && cap > 0) {
      const int32_t limit = std::min(cap, std::max(burst * 4, audioRate / 30));
      AAudioStream_setBufferSizeInFrames(audio,
          audioBuffer.open(burst, limit, AAudioStream_getXRunCount(audio)));
    }
    audioDry = true;
    audioReserve.restart(audioRanDry.load(std::memory_order_relaxed));
    const uint32_t prefill = std::min<uint32_t>(audioRate / 50, audioCapacity / 4);
    for (uint32_t i = 0; i < prefill * audioChannels; i++)
      audioQueue[i] = 0;
    audioWritten.store(prefill, std::memory_order_release);
    if (AAudioStream_requestStart(audio) != AAUDIO_OK) {
      AAudioStream_close(audio);
      audio = nullptr;
      return false;
    }
    return true;
  }
  void audioWrite(const int16_t *data, int frames) {
    if (!data || frames <= 0)
      return;
    if (!audio || AAudioStream_getState(audio) == AAUDIO_STREAM_STATE_DISCONNECTED) {
      // Opening a stream is a call to the audio server; do not repeat it on every frame.
      const auto now = Clock::now();
      if (now < nextAudioAttempt) return;
      nextAudioAttempt = now + retryDelay;
      if (!initAudio(audioRate, audioChannels)) return;
    }
    if (muted)
      return;
    uint32_t w = audioWritten.load(std::memory_order_relaxed);
    const auto now = Clock::now();
    const double sinceLastWrite = std::chrono::duration<double, std::milli>(now - lastAudioWrite).count();
    lastAudioWrite = now;
    if (const int32_t size = audioBuffer.grow(AAudioStream_getXRunCount(audio)))
      AAudioStream_setBufferSizeInFrames(audio, size);
    if (audioReserve.refill(audioRanDry.load(std::memory_order_acquire), sinceLastWrite))
      w = fillAudio(w, static_cast<uint32_t>(audioRate * audioReserve.targetMs() / 1000));
    const uint32_t r = audioRead.load(std::memory_order_acquire);
    const uint32_t queued = w - r;
    const int channels = std::clamp(audioChannels, 1, 2);
    const int inRate = inputSampleRate > 0 ? inputSampleRate : audioRate;
    const int outRate = audioRate > 0 ? audioRate : 48000;
    const uint32_t maxQueue = std::min<uint32_t>(
        audioCapacity - 64, static_cast<uint32_t>((outRate * 9) / 100));
    if (queued >= maxQueue || queued >= audioCapacity - 1) {
      for (int c = 0; c < channels; c++)
        prevSample[c] = data[(frames - 1) * channels + c];
      hasPrevSample = true;
      resamplePhase = 0.0;
      return;
    }
    if (!hasPrevSample) {
      for (int c = 0; c < channels; c++)
        prevSample[c] = data[c];
      hasPrevSample = true;
    }
    const double targetFill = outRate * audioReserve.targetMs() / 1000;
    const double fillError =
        (static_cast<double>(queued) - targetFill) / std::max<double>(1.0, outRate * 0.1);
    const double skew = std::clamp(1.0 + fillError * 0.005, 0.995, 1.005);
    // At other speeds the pitch changes with the speed. Before, the surplus was cut out of the
    // stream in whole frames, which sounded chopped.
    const double step = (static_cast<double>(inRate) / static_cast<double>(outRate)) * skew * speed * pace;
    const uint32_t room = std::min(audioCapacity - queued, maxQueue - queued);
    uint32_t outCount = 0;
    while (resamplePhase < static_cast<double>(frames) && outCount < room) {
      const int idx = std::clamp(static_cast<int>(resamplePhase), 0, frames - 1);
      const double frac = resamplePhase - static_cast<double>(idx);
      for (int c = 0; c < channels; c++) {
        const int16_t s0 = (idx == 0) ? prevSample[c] : data[(idx - 1) * channels + c];
        const int16_t s1 = data[idx * channels + c];
        const double interp = static_cast<double>(s0) +
                              (static_cast<double>(s1) - static_cast<double>(s0)) * frac;
        const int clamped = std::clamp(static_cast<int>(interp + (interp >= 0 ? 0.5 : -0.5)), -32768, 32767);
        audioQueue[((w + outCount) % audioCapacity) * channels + c] = static_cast<int16_t>(clamped);
      }
      outCount++;
      resamplePhase += step;
    }
    for (int c = 0; c < channels; c++)
      prevSample[c] = data[(frames - 1) * channels + c];
    if (outCount >= room) {
      resamplePhase = 0.0;
    } else {
      resamplePhase -= static_cast<double>(frames);
      if (resamplePhase < 0.0) resamplePhase = 0.0;
    }
    if (outCount > 0)
      audioWritten.store(w + outCount, std::memory_order_release);
  }
  /** Silence up to the given fill. Only for the writer's side. */
  uint32_t fillAudio(uint32_t written, uint32_t fill) {
    const uint32_t queued = written - audioRead.load(std::memory_order_acquire);
    const uint32_t missing = queued < fill ? std::min(fill, audioCapacity / 4) - queued : 0;
    for (uint32_t i = 0; i < missing; i++)
      for (int c = 0; c < audioChannels; c++)
        audioQueue[((written + i) % audioCapacity) * audioChannels + c] = 0;
    if (missing) audioWritten.store(written + missing, std::memory_order_release);
    return written + missing;
  }
  void pause(bool p) {
    paused = p;
    if (!audio) return;
    const aaudio_stream_state_t state = AAudioStream_getState(audio);
    if (p) {
      if (state == AAUDIO_STREAM_STATE_STARTED || state == AAUDIO_STREAM_STATE_STARTING) {
        if (AAudioStream_requestPause(audio) == AAUDIO_OK) {
          aaudio_stream_state_t nextState = state;
          AAudioStream_waitForStateChange(audio, state, &nextState, 50000000LL);
        }
      }
      flushAudio();
    } else {
      if (state != AAUDIO_STREAM_STATE_STARTED && state != AAUDIO_STREAM_STATE_STARTING &&
          state != AAUDIO_STREAM_STATE_DISCONNECTED && state != AAUDIO_STREAM_STATE_CLOSED) {
        // The queue was flushed on pause: start with the same short silence as a new stream,
        // or the first frames run dry and crackle.
        fillAudio(audioWritten.load(std::memory_order_relaxed),
                  static_cast<uint32_t>(audioRate * audioReserve.targetMs() / 1000));
        AAudioStream_requestStart(audio);
      }
    }
  }
  GLuint shader(GLenum type, const char *source) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &source, nullptr);
    glCompileShader(s);
    GLint compiled = GL_FALSE;
    glGetShaderiv(s, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE) { glDeleteShader(s); return 0; }
    return s;
  }
  bool attachContext() {
    EGLint format;
    if (!eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &format) ||
        ANativeWindow_setBuffersGeometry(window, 0, 0, format) != 0) return false;
    surface = eglCreateWindowSurface(display, config, window, nullptr);
    if (surface == EGL_NO_SURFACE || !eglMakeCurrent(display, surface, surface, context))
      return false;
    eglSwapInterval(display, 0);
    return true;
  }
  bool initGL() {
    if (context != EGL_NO_CONTEXT) {
      if (attachContext()) return true;
      resetGraphics(); // the driver may have dropped it in the background: start over below
    }
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    auto fail = [this] { resetGraphics(); return false; };
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr))
      return fail();
    displayInitialized = true;
    EGLint attrs[] = {EGL_RENDERABLE_TYPE,
                      EGL_OPENGL_ES2_BIT,
                      EGL_SURFACE_TYPE,
                      EGL_WINDOW_BIT,
                      EGL_RED_SIZE,
                      8,
                      EGL_GREEN_SIZE,
                      8,
                      EGL_BLUE_SIZE,
                      8,
                      EGL_NONE};
    EGLint n;
    if (!eglChooseConfig(display, attrs, &config, 1, &n) || !n)
      return fail();
    EGLint ctx[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, ctx);
    if (context == EGL_NO_CONTEXT || !attachContext()) return fail();
    GLuint v = shader(GL_VERTEX_SHADER,
                      "attribute vec2 p;attribute vec2 t;varying vec2 uv;void "
                      "main(){gl_Position=vec4(p,0.,1.);uv=t;}");
    GLuint f = shader(
        GL_FRAGMENT_SHADER,
        "precision mediump float;varying vec2 uv;uniform sampler2D image;uniform int u_bgra;void "
        "main(){vec4 c=texture2D(image,uv);gl_FragColor=vec4(u_bgra!=0?c.bgr:c.rgb,1.);}");
    if (!v || !f) { if(v) glDeleteShader(v); if(f) glDeleteShader(f); return fail(); }
    program = glCreateProgram();
    glAttachShader(program, v);
    glAttachShader(program, f);
    glBindAttribLocation(program, 0, "p");
    glBindAttribLocation(program, 1, "t");
    glLinkProgram(program);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) return fail();
    uBgra = glGetUniformLocation(program, "u_bgra");
    uImage = glGetUniformLocation(program, "image");
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 1);
    glUseProgram(program);
    if (uImage >= 0) glUniform1i(uImage, 0);

    static const GLfloat kQuadVertices[] = {
        -1.0f, -1.0f, 0.0f, 1.0f,
         1.0f, -1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 0.0f,
    };
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVertices), kQuadVertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), reinterpret_cast<const void*>(0));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                          reinterpret_cast<const void*>(2 * sizeof(GLfloat)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);

    glGenTextures(kTextureCount, textures);
    for (int i = 0; i < kTextureCount; ++i) {
      glBindTexture(GL_TEXTURE_2D, textures[i]);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      texWidths[i] = texHeights[i] = 0;
      texLinear[i] = -1;
    }
    texIndex = 0;
    return true;
  }
  // The core's own picture, which it keeps until its next frame.
  const uint32_t *lastPixels = nullptr;
  int lastWidth = 0, lastHeight = 0;
  bool lastBgra = false;
  void present(const uint32_t *pixels, int w, int h, bool bgra = false) {
    lastPixels = pixels;
    lastWidth = w;
    lastHeight = h;
    lastBgra = bgra;
    if (!window || !pixels || w <= 0 || h <= 0)
      return;
    if (!presentDue()) return;
    if (surface == EGL_NO_SURFACE) {
      if (lastPresent < nextGraphicsAttempt) return;
      if (!initGL()) {
        nextGraphicsAttempt = lastPresent + retryDelay;
        return;
      }
    }
    syncFrameRate(window);
    if (eglGetCurrentContext() != context || eglGetCurrentSurface(EGL_DRAW) != surface) {
      if (!eglMakeCurrent(display, surface, surface, context)) {
        resetGraphics();
        return;
      }
    }
    EGLint sw = 0, sh = 0;
    eglQuerySurface(display, surface, EGL_WIDTH, &sw);
    eglQuerySurface(display, surface, EGL_HEIGHT, &sh);
    if (sw <= 0 || sh <= 0)
      return;
    glViewport(0, 0, sw, sh);
    glClear(GL_COLOR_BUFFER_BIT);
    const double ratio = displayAspect > 0 ? displayAspect :
        (displayAspect == 0 && defaultAspect > 0 ? defaultAspect : double(w) / h);
    const auto viewport = displayViewport(sw, sh, ratio);
    if (!viewport.width || !viewport.height) return;
    glViewport(viewport.x, viewport.y, viewport.width, viewport.height);
    glUseProgram(program);
    if (uBgra >= 0) glUniform1i(uBgra, bgra ? 1 : 0);

    texIndex = (texIndex + 1) % kTextureCount;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textures[texIndex]);
    const int wantLinear = linear ? 1 : 0;
    if (texLinear[texIndex] != wantLinear) {
      const GLint filter = linear ? GL_LINEAR : GL_NEAREST;
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
      texLinear[texIndex] = wantLinear;
    }
    if (texWidths[texIndex] != w || texHeights[texIndex] != h) {
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
      texWidths[texIndex] = w;
      texHeights[texIndex] = h;
    } else {
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    }

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), reinterpret_cast<const void*>(0));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                          reinterpret_cast<const void*>(2 * sizeof(GLfloat)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    if (!eglSwapBuffers(display, surface)) { resetGraphics(); return; }
  }
};
static std::string utf(JNIEnv *e, jstring s) {
  if (!s)
    return {};
  const char *p = e->GetStringUTFChars(s, nullptr);
  std::string r(p);
  e->ReleaseStringUTFChars(s, p);
  return r;
}
static std::vector<uint8_t> readBytes(const std::string &path) {
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  if (!f)
    return {};
  auto n = f.tellg();
  if (n <= 0 || n > 64 * 1024 * 1024)
    return {};
  std::vector<uint8_t> b((size_t)n);
  f.seekg(0);
  if (!f.read((char *)b.data(), n))
    return {};
  return b;
}
static bool writeParts(const std::string &path, const void *head, size_t headSize,
                       const void *bytes, size_t size, bool durable) {
  std::string tmp = path + ".tmp";
  FILE *f = fopen(tmp.c_str(), "wb");
  if (!f)
    return false;
  bool ok = fwrite(head, 1, headSize, f) == headSize && fwrite(bytes, 1, size, f) == size &&
            fflush(f) == 0 && (!durable || fsync(fileno(f)) == 0);
  ok = fclose(f) == 0 && ok;
  if (ok)
    ok = rename(tmp.c_str(), path.c_str()) == 0;
  if (!ok)
    remove(tmp.c_str());
  return ok;
}
static bool writeBytes(const std::string &path, const void *bytes, size_t size) {
  return writeParts(path, "", 0, bytes, size, true);
}
/** Keeps a file that cannot be used, instead of letting the next save overwrite it. */
static bool setAside(const std::string &path, const char *reason) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now).count();
  return rename(path.c_str(), (path + "." + reason + "-" + std::to_string(seconds)).c_str()) == 0;
}
static uint64_t hashBytes(const uint8_t *p, size_t n) {
  uint64_t h = 1469598103934665603ULL;
  while (n--) {
    h ^= *p++;
    h *= 1099511628211ULL;
  }
  return h;
}
/** Hash of quick saves: eight bytes a step, for an N64 state has 16 MB. SaveStateFileIntegrity.kt has the same. */
static uint64_t hashState(const uint8_t *p, size_t n) {
  constexpr uint64_t prime = 1099511628211ULL;
  uint64_t lanes[4] = {1469598103934665603ULL, 1469598103934665604ULL,
                       1469598103934665605ULL, 1469598103934665606ULL};
  for (; n >= 32; p += 32, n -= 32) {
    uint64_t words[4];
    memcpy(words, p, sizeof(words));
    for (int i = 0; i < 4; ++i) {
      const uint64_t h = lanes[i] ^ words[i];
      lanes[i] = ((h << 29) | (h >> 35)) * prime;
    }
  }
  uint64_t h = 1469598103934665603ULL;
  for (const uint64_t lane : lanes)
    h = (h ^ lane ^ (lane >> 32)) * prime;
  while (n--)
    h = (h ^ *p++) * prime;
  return h;
}
/** With background set the write happens later; a failed one is repeated by the next call. */
static bool writeBytesIfChanged(const std::string &path, const void *bytes,
                                size_t size, uint64_t &lastHash,
                                size_t &lastSize, bool background = false) {
  if (!bytes || size == 0)
    return true;
  if (SaveWriter::get().takeFailure(path)) {
    lastHash = 0;
    lastSize = 0;
  }
  const uint64_t h = hashBytes(static_cast<const uint8_t *>(bytes), size);
  if (size == lastSize && h == lastHash)
    return true;
  if (background) {
    SaveWriter::get().submit(path, bytes, size);
  } else {
    SaveWriter::get().drain(); // an older copy must not land after this one
    if (!writeBytes(path, bytes, size))
      return false;
  }
  lastHash = h;
  lastSize = size;
  return true;
}
struct StateHeader {
  // "ECSTATE2". Saves of older versions say "ECSTATE1" and are hashed byte by byte.
  static constexpr uint64_t FIRST_MAGIC = 0x3145544154534345ULL;
  uint64_t magic = 0x3245544154534345ULL, rom = 0, checksum = 0, size = 0;
};
static bool saveEnvelope(const std::string &p, uint64_t rom,
                         const std::vector<uint8_t> &b) {
  StateHeader h;
  h.rom = rom;
  h.size = b.size();
  h.checksum = hashState(b.data(), b.size());
  // The app syncs and verifies this staged file on its own thread before it replaces a slot.
  return writeParts(p, &h, sizeof(h), b.data(), b.size(), false);
}
static std::vector<uint8_t> loadEnvelope(const std::string &p, uint64_t rom) {
  auto b = readBytes(p);
  if (b.size() < sizeof(StateHeader))
    return {};
  StateHeader h;
  memcpy(&h, b.data(), sizeof(h));
  const bool first = h.magic == StateHeader::FIRST_MAGIC;
  if ((!first && h.magic != StateHeader{}.magic) || h.rom != rom ||
      h.size != b.size() - sizeof(h))
    return {};
  const uint8_t *state = b.data() + sizeof(h);
  if (h.checksum != (first ? hashBytes(state, h.size) : hashState(state, h.size)))
    return {};
  return {b.begin() + sizeof(h), b.end()};
}
