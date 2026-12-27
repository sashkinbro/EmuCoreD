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

// A pixel shader may write its second target only, and leave out the first. The Adreno 750 does not survive such a shader: each
// draw hangs for a third of a second, the second one loses the device (Nintendo Land, Captain Falcon's Twister Race). Such
// shaders get an output for the targets they skip too. Nothing is bound there, so nothing is drawn.
constexpr uint32 Latte_SkippedTargets(uint32 written)
{
	uint32 below = written;
	for (uint32 shift = 1; shift < 8; shift <<= 1)
		below |= below >> shift;
	return below & ~written;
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

// In how many frames in a row something was done to a picture. A draw whose shaders still compile may be left out of a
// picture that is made in every frame: the next frame makes up for it. One left out of a picture that is drawn once is lost
// for good: the cards in the menu of Wii Party U stayed black when the game was started for the first time.
struct LatteFramesInRow
{
	uint32 last{};
	uint32 count{};

	void Note(uint32 frame)
	{
		if (frame == last && count != 0)
			return;
		count = frame - last <= 4 ? count + 1 : 1; // games may take turns between a few pictures
		last = frame;
	}
	bool IsSteady(uint32 frame) const { return count >= 8 && frame - last <= 4; }
};

// A frame after one with few draws: a loading screen, a menu, the start of a scene. Games make pictures for later there, and
// often in the target that they use for everything: each card of Wii Party U is a scene of 300 draws in one single frame, made
// smaller into its picture. A stop is not felt there, while in play it is.
class LatteSceneStart
{
public:
	void NextFrame(uint32 drawCounter)
	{
		m_drawsBefore = drawCounter - m_counterAtStart + m_leftOut;
		m_counterAtStart = drawCounter;
		m_leftOut = 0;
	}
	void NoteLeftOut() { m_leftOut++; }
	bool IsStart() const { return m_drawsBefore < 64; }

private:
	uint32 m_drawsBefore{};
	uint32 m_counterAtStart{};
	uint32 m_leftOut{};
};
inline LatteSceneStart g_latteSceneStart;

// How long the game may stand still for draws that would better not be left out. On a slow phone a new scene can take many
// seconds to compile, and there missing things are better than no picture at all.
class LatteCompileWaits
{
public:
	static constexpr uint64 kMostUs = 3'000'000;

	bool MayWait(uint64 nowUs)
	{
		m_leftUs = std::min(kMostUs, m_leftUs + (nowUs - m_lastUs) / 4);
		m_lastUs = nowUs;
		return m_leftUs != 0;
	}
	void Waited(uint64 fromUs, uint64 toUs)
	{
		MayWait(fromUs);
		m_leftUs -= std::min(m_leftUs, toUs - fromUs);
		m_lastUs = toUs;
	}

private:
	uint64 m_leftUs{kMostUs};
	uint64 m_lastUs{};
};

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
