// Copyright 2026 EmuCoreD
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <atomic>
#include <mutex>
#include <utility>
#include "common/logging/log.h"
#include "video_core/shader_preset.h"

#ifdef ANDROID
#include <dlfcn.h>
#endif

namespace VideoCore::ShaderPreset {

namespace {
std::mutex selection_mutex;
std::string selected_path;
std::atomic<u64> selected_generation{0};
} // Anonymous namespace

void Select(std::string path) {
    std::scoped_lock lock{selection_mutex};
    if (path == selected_path) {
        return;
    }
    selected_path = std::move(path);
    selected_generation.fetch_add(1, std::memory_order_release);
}

u64 Generation() {
    return selected_generation.load(std::memory_order_acquire);
}

Selection Current() {
    std::scoped_lock lock{selection_mutex};
    return {selected_path, selected_generation.load(std::memory_order_relaxed)};
}

void* FindFunction(const char* name) {
#ifdef ANDROID
    static void* const library = dlopen("liblibrashader_capi.so", RTLD_NOW | RTLD_LOCAL);
    return library ? dlsym(library, name) : nullptr;
#else
    return nullptr;
#endif
}

libra_shader_preset_t Load(const std::string& path) {
    static const auto create = Find<PFN_libra_preset_create>("libra_preset_create");
    libra_shader_preset_t preset{};
    if (!create || !Succeeded(create(path.c_str(), &preset), "Reading the shader preset")) {
        return nullptr;
    }
    return preset;
}

bool Succeeded(libra_error_t error, const char* what) {
    if (!error) {
        return true;
    }
    static const auto write = Find<PFN_libra_error_write>("libra_error_write");
    static const auto free_string = Find<PFN_libra_error_free_string>("libra_error_free_string");
    static const auto free_error = Find<PFN_libra_error_free>("libra_error_free");
    char* message{};
    if (write && write(error, &message) == 0 && message) {
        LOG_ERROR(Render, "{} failed: {}", what, message);
        if (free_string) {
            free_string(&message);
        }
    } else {
        LOG_ERROR(Render, "{} failed", what);
    }
    if (free_error) {
        free_error(&error);
    }
    return false;
}

} // namespace VideoCore::ShaderPreset
