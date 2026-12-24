// Copyright 2026 EmuCoreD
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <string>
#include <librashader.h>
#include "common/common_types.h"

/// The RetroArch (.slangp) preset chosen by the frontend, and access to librashader, which runs it.
/// Define LIBRA_RUNTIME_VULKAN or LIBRA_RUNTIME_OPENGL before including this for that runtime's types.
namespace VideoCore::ShaderPreset {

struct Selection {
    std::string path; ///< Empty when no preset is chosen
    u64 generation{}; ///< Changes with every choice
};

/// Chooses the preset file; an empty path turns shaders off. Any thread may call this.
void Select(std::string path);

/// Changes with every choice. Cheap enough to ask on each frame.
u64 Generation();

Selection Current();

/// Address of a librashader function, or null when the library is not part of the build.
void* FindFunction(const char* name);

template <typename T>
T Find(const char* name) {
    return reinterpret_cast<T>(FindFunction(name));
}

/// Reads a preset file. Returns null on failure. A chain takes ownership of the result.
libra_shader_preset_t Load(const std::string& path);

/// True when there is no error. Otherwise logs and frees it.
bool Succeeded(libra_error_t error, const char* what);

} // namespace VideoCore::ShaderPreset
