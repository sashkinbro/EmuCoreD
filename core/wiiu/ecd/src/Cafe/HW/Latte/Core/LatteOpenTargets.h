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
