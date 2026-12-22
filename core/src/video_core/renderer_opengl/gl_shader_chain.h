// Copyright 2026 EmuCoreD
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <array>
#include <memory>
#include "common/common_types.h"
#include "common/math_util.h"

namespace OpenGL {

/// Runs the chosen RetroArch preset over each emulated screen, after the window's frame is drawn.
/// Belongs to the thread and context that draw the frame.
class ShaderChain {
public:
    /// Presets may keep earlier frames, so every place a screen is shown in has a chain of its own.
    static constexpr std::size_t SLOTS = 6;

    ShaderChain();
    ~ShaderChain();

    /// Takes over a newly chosen preset. Returns false when there is nothing to run.
    bool Update();

    /// Returns the framebuffer to draw the unscaled screen into, or 0 when the preset fails.
    u32 PrepareSource(std::size_t slot, u32 width, u32 height, u32 out_width, u32 out_height);

    /// Runs the preset over the drawn source and puts the result into the rectangle of the target.
    void Apply(std::size_t slot, u32 target, u32 target_height,
               const Common::Rectangle<u32>& rect);

private:
    struct Slot;

    std::array<std::unique_ptr<Slot>, SLOTS> slots;
    u64 generation{};
    bool enabled{};
    bool failed{};
};

} // namespace OpenGL
