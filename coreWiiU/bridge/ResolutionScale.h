// SPDX-License-Identifier: GPL-3.0-or-later
// The internal resolution. The pictures the game draws its screens on are made smaller or larger than the game asked
// for; everything else keeps its size. Works in every game, without a graphic pack.
#pragma once

#include "Common/precompiled.h"

class LatteTexture;
class LatteTextureView;

namespace emucored
{
	// Call it before the game starts: pictures that exist keep their size.
	void SetResolutionScale(double scale);
}

// Gives a new picture its size.
void EmuCoreD_ChooseSize(LatteTexture& texture);
// Fits data the game loads into a picture that has another size here. nullptr: it cannot be fitted.
const void* EmuCoreD_FitUpload(const LatteTexture& texture, sint32& width, sint32& height, const void* pixels, sint32 mip, uint32& size);
// Copies between two pictures whose sizes were changed differently. The rectangle is in the game's own pixels.
void EmuCoreD_CopyRescaled(LatteTexture* src, sint32 srcMip, sint32 srcX, sint32 srcY, sint32 srcSlice, LatteTexture* dst, sint32 dstMip,
	sint32 dstX, sint32 dstY, sint32 dstSlice, sint32 width, sint32 height, sint32 slices);
// The picture in the game's own size, for the game to read.
LatteTextureView* EmuCoreD_OriginalSize(LatteTextureView* view);
void EmuCoreD_ForgetTwin(LatteTexture* texture);
// VulkanRenderer.cpp: the next image copy stretches to this size.
void EmuCoreD_StretchNextCopy(uint32 width, uint32 height);
