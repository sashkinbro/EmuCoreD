#ifndef ECD_ANDROID_RETROARCH_OUTPUT_SCALE_H
#define ECD_ANDROID_RETROARCH_OUTPUT_SCALE_H

#include <algorithm>
#include <cmath>

#include "types.h"

namespace EcdAndroid
{

struct RetroArchOutputSize
{
    ecd::u32 screenWidth = 0;
    ecd::u32 screenHeight = 0;
    ecd::u32 atlasWidth = 0;
    ecd::u32 atlasHeight = 0;
    ecd::u32 bottomOffsetY = 0;
    ecd::u32 requestedWidth = 0;
    ecd::u32 requestedHeight = 0;
    bool clamped = false;
};

constexpr ecd::u64 kMaxRetroArchOutputPixels = 2048ull * 1536ull;
constexpr ecd::u64 kRetroArchOutputPixelBudget = 20ull * 1000ull * 1000ull;

inline RetroArchOutputSize computeRetroArchOutputSize(
    ecd::u32 layoutWidth,
    ecd::u32 layoutHeight,
    ecd::u32 floorWidth,
    ecd::u32 floorHeight,
    ecd::u32 passCount)
{
    RetroArchOutputSize size{};

    const bool haveLayout = layoutWidth > 0 && layoutHeight > 0;
    const ecd::u32 minWidth = haveLayout ? 1u : std::max(1u, floorWidth);
    const ecd::u32 minHeight = haveLayout ? 1u : std::max(1u, floorHeight);
    ecd::u32 width = std::max(minWidth, layoutWidth);
    ecd::u32 height = std::max(minHeight, layoutHeight);

    size.requestedWidth = width;
    size.requestedHeight = height;

    const ecd::u64 passes = std::max(1u, passCount);
    const ecd::u64 allowedPixels = std::min(kMaxRetroArchOutputPixels, kRetroArchOutputPixelBudget / passes);
    const ecd::u64 requestedPixels = static_cast<ecd::u64>(width) * static_cast<ecd::u64>(height);
    if (requestedPixels > allowedPixels)
    {
        const double factor = std::sqrt(static_cast<double>(allowedPixels) / static_cast<double>(requestedPixels));
        width = std::max(minWidth, static_cast<ecd::u32>(width * factor));
        height = std::max(minHeight, static_cast<ecd::u32>(height * factor));
        size.clamped = true;
    }

    size.screenWidth = width;
    size.screenHeight = height;
    const ecd::u32 gap = std::max(1u, (height + 48u) / 96u);
    size.atlasWidth = width;
    size.atlasHeight = height * 2u + gap;
    size.bottomOffsetY = height + gap;
    return size;
}

}

#endif
