// Copyright 2019-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <android/native_window_jni.h>
#include "common/android_utils.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "input_common/main.h"
#include "jni/emu_window/emu_window.h"
#include "jni/id_cache.h"
#include "jni/input_manager.h"
#include "network/network.h"
#include "video_core/renderer_base.h"

bool EmuWindow_Android::OnSurfaceChanged(ANativeWindow* surface) {
    std::scoped_lock lock{window_mutex};
    int temp_width = (surface == nullptr) ? 0 : ANativeWindow_getWidth(surface);
    int temp_height = (surface == nullptr) ? 0 : ANativeWindow_getHeight(surface);
    if (render_window == surface && temp_width == window_width && temp_height == window_height) {
        return false;
    }
    window_width = temp_width;
    window_height = temp_height;
    render_window = surface;
    window_info.type = Frontend::WindowSystemType::Android;
    window_info.render_surface = surface;
    StopPresenting();
    OnFramebufferSizeChanged();
    return true;
}

std::pair<unsigned, unsigned> EmuWindow_Android::ToLayout(int x, int y) const {
    // A window below the minimum size gets a larger layout, which is then drawn smaller.
    const auto& layout = GetFramebufferLayout();
    const auto scaled = [](int value, unsigned from, unsigned to) {
        const auto position = static_cast<unsigned>(std::max(value, 0));
        return from == 0 || from == to
                   ? position
                   : static_cast<unsigned>(static_cast<std::uint64_t>(position) * to / from);
    };
    return {scaled(x, window_width, layout.width), scaled(y, window_height, layout.height)};
}

bool EmuWindow_Android::OnTouchEvent(int x, int y, bool pressed) {
    if (pressed) {
        const auto [layout_x, layout_y] = ToLayout(x, y);
        return TouchPressed(layout_x, layout_y);
    }

    TouchReleased();
    return true;
}

void EmuWindow_Android::OnTouchMoved(int x, int y) {
    const auto [layout_x, layout_y] = ToLayout(x, y);
    TouchMoved(layout_x, layout_y);
}

void EmuWindow_Android::OnFramebufferSizeChanged() {
    const bool is_portrait_mode = (AndroidUtils::IsPortraitMode() && !is_secondary);
    UpdateCurrentFramebufferLayout(window_width, window_height, is_portrait_mode);
}

EmuWindow_Android::EmuWindow_Android(ANativeWindow* surface, bool is_secondary)
    : EmuWindow{is_secondary}, host_window(surface) {
    LOG_DEBUG(Frontend, "Initializing EmuWindow_Android");
    if (!surface) {
        // The secondary window exists before the frontend attaches its
        // surface (pull-out second screen panel); that is expected.
        if (is_secondary) {
            LOG_INFO(Frontend, "Secondary window created without a surface");
        } else {
            LOG_CRITICAL(Frontend, "surface is nullptr");
        }
        return;
    }

    window_width = ANativeWindow_getWidth(surface);
    window_height = ANativeWindow_getHeight(surface);
    // The renderer draws the second screen only when its surface is known here. Without this the
    // panel stayed empty whenever it was ready before the game started.
    window_info.type = Frontend::WindowSystemType::Android;
    window_info.render_surface = surface;
}

EmuWindow_Android::~EmuWindow_Android() {
    DestroyWindowSurface();
    DestroyContext();
}

void EmuWindow_Android::MakeCurrent() {
    if (core_context) {
        core_context->MakeCurrent();
    }
}

void EmuWindow_Android::DoneCurrent() {
    // A secondary window may have no surface/context yet, or initialization
    // may have failed. Cleanup must still be safe for those partial windows.
    if (core_context) {
        core_context->DoneCurrent();
    }
}
