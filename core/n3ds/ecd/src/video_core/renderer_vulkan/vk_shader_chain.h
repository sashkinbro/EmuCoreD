// Copyright 2026 EmuCoreD
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <array>
#include <atomic>
#include <memory>
#include "common/common_types.h"
#include "common/math_util.h"

namespace Vulkan {

class Instance;
class PresentWindow;
class Scheduler;
struct Frame;

/// Runs the chosen RetroArch preset over each emulated screen, after the window's frame is drawn.
class ShaderChain {
public:
    /// Presets may keep earlier frames, so every place a screen is shown in has a chain of its own.
    static constexpr std::size_t SLOTS = 6;

    explicit ShaderChain(const Instance& instance, Scheduler& scheduler,
                         PresentWindow& present_window);
    ~ShaderChain();

    /// Takes over a newly chosen preset. Returns false when there is nothing to run.
    bool Update();

    /// Returns the image to draw the unscaled screen into, or null when the preset does not work.
    Frame* PrepareSource(std::size_t slot, u32 width, u32 height, u32 out_width, u32 out_height);

    /// Runs the preset over the drawn source and puts the result into the rectangle of the target.
    void Apply(std::size_t slot, const Frame* target, const Common::Rectangle<u32>& rect);

private:
    struct Slot;

    void Clear();
    void DestroyFrame(Frame& frame);

    const Instance& instance;
    Scheduler& scheduler;
    PresentWindow& present_window;
    std::array<std::unique_ptr<Slot>, SLOTS> slots;
    u64 generation{};
    bool enabled{};
    std::atomic_bool failed{};
};

} // namespace Vulkan
