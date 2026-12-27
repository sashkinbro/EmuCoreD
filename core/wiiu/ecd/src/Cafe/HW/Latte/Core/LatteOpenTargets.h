// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The targets of a framebuffer: views of color pictures and of the depth buffer, compared by identity
struct LatteTargetSet
{
	const void* color[8]{};
	const void* depth{};
	bool stencil{};
	uint32 width{};
	uint32 height{};
};

// What the open render pass has beyond the targets that the draw uses. The draw must neither write nor read these
struct LatteExtraTargets
{
	uint8 color{}; // one bit per color picture
	bool depth{};

	bool Any() const { return color != 0 || depth; }
	uint32 Bits() const { return color | (depth ? 0x100u : 0u); }
	static LatteExtraTargets FromBits(uint32 bits) { return {(uint8)bits, (bits & 0x100) != 0}; }
};

// A tiled GPU stores all targets and loads them again when a render pass ends and another begins. Lights drawn in two steps
// (first the stencil alone, then the picture) switch targets for each light: Watch Dogs did it eighty times a frame.
// Whether the draw can stay in the open pass, which has every target of the draw and maybe more
inline bool Latte_CanStayInPass(const LatteTargetSet& open, const LatteTargetSet& wanted, LatteExtraTargets& extra)
{
	extra = {};
	if (open.width != wanted.width || open.height != wanted.height)
		return false; // the smallest target limits what is drawn
	bool usesAny = false;
	for (uint32 i = 0; i < 8; i++)
	{
		if (wanted.color[i])
		{
			if (open.color[i] != wanted.color[i])
				return false;
			usesAny = true;
		}
		else if (open.color[i])
			extra.color |= (uint8)(1u << i);
	}
	if (wanted.depth)
	{
		if (open.depth != wanted.depth || open.stencil != wanted.stencil)
			return false;
		usesAny = true;
	}
	else if (open.depth)
		extra.depth = true;
	return usesAny;
}

// A picture in tiles lies in memory in one of eight layouts, given by three bits of its address. A game may use the next one
// in every frame. What the GPU has drawn in a layout is there when the picture is sampled in the same one; in another it has
// to be read from memory. A target may be drawn into its image of the exact size (LatteTexture_FindUnpadded), then both have
// to know the layout. The Amazing Spider-Man 2 lost all its lit things in seven of eight frames, as only the other one did
constexpr uint32 kLatteLayoutBits = 0x700;

template<typename TImage>
void Latte_DrawnInLayout(TImage& target, TImage& drawn, uint32 layout)
{
	target.lastRenderTargetSwizzle = drawn.lastRenderTargetSwizzle = layout & kLatteLayoutBits;
}

// False: the picture has to be read from memory
template<typename TImage>
bool Latte_HasLayout(TImage& image, uint32 layout)
{
	if (image.swizzle != layout && image.lastRenderTargetSwizzle == layout)
		image.swizzle = layout;
	return image.swizzle == layout;
}

// The size of a pass as the game sees it, and as it is drawn. Both are of the first image that is bound: the registers give
// it in whole tiles, 1088 lines for 1080. With one from the registers and one from the image, a pass that has only a depth
// buffer was a little lower than the picture drawn after it: Monster Hunter 3 Ultimate had holes in all models
struct LattePassSize
{
	sint32 width{}, height{};
	sint32 drawnWidth{}, drawnHeight{};

	template<typename TImage>
	void Add(const TImage& image, sint32 mip)
	{
		if (width != 0)
			return;
		image.GetSize(width, height, mip);
		image.GetEffectiveSize(drawnWidth, drawnHeight, mip);
	}
	bool IsResized() const { return width != drawnWidth || height != drawnHeight; }
};
