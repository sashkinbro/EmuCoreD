// Copyright 2019-2025 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "jni/emu_window/emu_window.h"

namespace Core {
class System;
}

struct ANativeWindow;

class EmuWindow_Android_OpenGL : public EmuWindow_Android {
public:
    EmuWindow_Android_OpenGL(Core::System& system, ANativeWindow* surface, bool is_secondary,
                             EGLContext* sharedContext = NULL);
    ~EmuWindow_Android_OpenGL() override;

    void TryPresenting() override;
    bool NeedsFrameCallbacks() const override {
        return true;
    }
    void StopPresenting() override;
    void PollEvents() override;
    EGLContext* GetEGLContext() override;
    std::unique_ptr<GraphicsContext> CreateSharedContext() const override;

private:
    bool CreateWindowSurface() override;
    void DestroyWindowSurface() override;
    void DestroyContext() override;

private:
    Core::System& system;
    EGLConfig egl_config;
    EGLSurface egl_surface{};
    EGLContext egl_context{};
    EGLDisplay egl_display{};
    bool owns_context = false;
    bool display_initialized = false;

    enum class PresentingState {
        Initial,
        Running,
        Stopped,
    };
    PresentingState presenting_state{};
    /// What the current surface was given: it starts with neither a frame nor an interval.
    bool frame_presented = false;
    int swap_interval = -1;
};
