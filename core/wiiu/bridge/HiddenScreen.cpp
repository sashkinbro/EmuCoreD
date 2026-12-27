// SPDX-License-Identifier: GPL-3.0-or-later
// See HiddenScreen.h. All calls come from the core's graphics thread.
#include "HiddenScreen.h"

#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteCachedFBO.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/Core/LatteTexture.h"
#include "Cafe/HW/Latte/ISA/LatteReg.h"

namespace
{
	constexpr uint32 kSureAfter = 30;	   // frames without a use before a run is left out
	constexpr uint32 kMaxSureAfter = 7680; // after wrong guesses
	constexpr uint32 kSameScene = 30;	   // a run that was away for more frames than this has to prove itself again
	constexpr sint32 kMaxRuns = 8;		   // runs of one picture in a frame that are told apart

	struct Run
	{
		uint32 used = 0;  // the last frame in which something needed it
		uint32 frame = 0; // the last frame in which it was written
		uint32 pitch = 0, height = 0; // how much of the memory it covers

		void Cover(uint32 newPitch, uint32 newHeight)
		{
			pitch = std::max(pitch, newPitch);
			height = std::max(height, newHeight);
		}
	};

	struct Target
	{
		uint32 frame = 0;
		sint32 run = -1;
		uint32 below = 0;	  // the runs whose content may still show through the current one, one bit each
		bool sampled = true;  // the content was used: the next write starts a new run
		bool leftOut = false; // the current run is not needed
		bool stale = false;	  // something of the content was left out
		bool partial = false; // has layers or mip levels, which are written one by one
		uint32 sureAfter = kSureAfter;
		std::array<Run, kMaxRuns> runs;
	};

	std::unordered_map<MPTR, Target> s_targets;
	uint32 s_forgotten = 0; // the frame of the last wrong guess

	uint32 Frame()
	{
		return LatteGPUState.frameCounter + 1;
	}

	bool Enabled()
	{
		static const bool s_enabled = PerfLog::Tunable("skip_hidden", 1) != 0;
		return s_enabled;
	}

	// The current content is needed. If something of it was left out, the scene has changed and nothing learned holds.
	void MarkUsed(Target& target, bool wrongGuess)
	{
		const uint32 frame = Frame();
		for (sint32 i = 0; i < kMaxRuns; i++)
			if (i == target.run || ((target.below >> i) & 1) != 0)
				target.runs[i].used = frame;
		if (!target.stale)
			return;
		target.stale = false;
		if (wrongGuess && s_forgotten != frame)
			target.sureAfter = std::min(target.sureAfter * 4, kMaxSureAfter);
		s_forgotten = frame;
		for (auto& [address, other] : s_targets)
		{
			other.leftOut = false;
			for (Run& run : other.runs)
				run.used = frame;
		}
	}

	void NoteUse(MPTR address, bool wrongGuess)
	{
		const auto it = s_targets.find(address);
		if (it == s_targets.end())
			return;
		it->second.sampled = true;
		MarkUsed(it->second, wrongGuess);
	}

	// <whole>: the write replaces all of the content that <pitch> x <height> covers. Returns whether the run is not needed.
	bool Write(Target& target, bool clear, bool whole, uint32 pitch, uint32 height)
	{
		const uint32 frame = Frame();
		height = (height + 15) & ~15u; // a cleared surface has the height that the game asked for, a target the padded one
		if (target.frame == frame && !target.sampled && !clear)
		{
			if (target.run < kMaxRuns)
				target.runs[target.run].Cover(pitch, height);
			return target.leftOut;
		}
		const sint32 next = target.frame == frame ? target.run + 1 : 0;
		if (target.run >= 0 && target.run < kMaxRuns)
			target.below |= 1u << target.run;
		if (whole && !target.partial)
		{
			// Two pictures of different sizes can share the address: what sticks out of this one stays. Batman: Arkham
			// Origins clears the depth buffer of the TV and then, in the same memory, the smaller one of the GamePad.
			for (sint32 i = 0; i < kMaxRuns; i++)
				if (target.runs[i].pitch <= pitch && target.runs[i].height <= height)
					target.below &= ~(1u << i);
			target.stale &= target.below != 0;
		}
		target.leftOut = false;
		if (next < kMaxRuns)
		{
			Run& run = target.runs[next];
			if (frame - run.frame > kSameScene)
				run.used = frame;
			run.frame = frame;
			if (((target.below >> next) & 1) == 0)
				run.pitch = run.height = 0;
			run.Cover(pitch, height);
			target.leftOut = frame - run.used >= target.sureAfter;
		}
		target.frame = frame;
		target.run = next;
		target.sampled = false;
		return target.leftOut;
	}

	// The first draw paints the whole picture: a triangle over all of it that neither blends nor tests anything.
	bool PaintsAll(const LatteTexture* texture, uint32 colorIndex, uint32 vertices)
	{
		const auto& registers = LatteGPUState.contextNew;
		const auto& colorControl = registers.CB_COLOR_CONTROL;
		if (vertices != 3 || ((colorControl.get_BLEND_MASK() >> colorIndex) & 1) != 0 || colorControl.get_ROP() != Latte::LATTE_CB_COLOR_CONTROL::E_LOGICOP::COPY)
			return false;
		if (((registers.CB_TARGET_MASK.get_MASK() >> (colorIndex * 4)) & 0xF) != 0xF)
			return false;
		if (registers.DB_DEPTH_CONTROL.get_Z_ENABLE() || registers.DB_DEPTH_CONTROL.get_STENCIL_ENABLE())
			return false;
		const float halfWidth = registers.PA_CL_VPORT_XSCALE.get_SCALE(), halfHeight = -registers.PA_CL_VPORT_YSCALE.get_SCALE();
		if (registers.PA_CL_VPORT_XOFFSET.get_OFFSET() - halfWidth > 0.0f || registers.PA_CL_VPORT_YOFFSET.get_OFFSET() - halfHeight > 0.0f)
			return false;
		if (registers.PA_SC_GENERIC_SCISSOR_TL.get_TL_X() != 0 || registers.PA_SC_GENERIC_SCISSOR_TL.get_TL_Y() != 0)
			return false;
		// a render target is as wide as its pitch, a multiple of 64 pixels, and its height is rounded up to 16
		const uint32 width = std::min((uint32)(halfWidth * 2.0f), (uint32)registers.PA_SC_GENERIC_SCISSOR_BR.get_BR_X());
		const uint32 height = std::min((uint32)(halfHeight * 2.0f), (uint32)registers.PA_SC_GENERIC_SCISSOR_BR.get_BR_Y());
		return ((width + 63) & ~63u) >= (uint32)texture->width && ((height + 15) & ~15u) >= (uint32)texture->height;
	}

	Target& Find(const LatteTextureView* view)
	{
		Target& target = s_targets[view->baseTexture->physAddress];
		target.partial |= view->baseTexture->depth > 1 || view->baseTexture->mipLevels > 1;
		return target;
	}

	void NoteSourcesLeftOut(const LatteDecompilerShader* shader, const _LatteRegisterSetTextureUnit* units)
	{
		if (!shader)
			return;
		for (sint32 i = 0; i < shader->textureUnitListCount; i++)
		{
			const auto& unit = units[shader->textureUnitList[i]];
			const MPTR address = unit.word2.get_BASE_ADDRESS() << 8;
			EmuCoreD_NoteUseLeftOut(Latte::TM_IsMacroTiled(unit.word0.get_TILE_MODE()) ? address & ~(7 << 8) : address);
		}
	}
} // namespace

void EmuCoreD_NoteShown(MPTR address)
{
	NoteUse(address, false);
}

void EmuCoreD_NoteTextureUse(MPTR address)
{
	NoteUse(address, true);
}

void EmuCoreD_NoteUseLeftOut(MPTR address)
{
	if (const auto it = s_targets.find(address); it != s_targets.end())
		it->second.sampled = true;
}

bool EmuCoreD_SkipClear(MPTR address, uint32 pitch, uint32 height)
{
	if (!Enabled())
		return false;
	const auto it = s_targets.find(address);
	if (it == s_targets.end())
		return false;
	Target& target = it->second;
	const bool leftOut = Write(target, true, true, pitch, height);
	target.stale |= leftOut;
	return leftOut;
}

bool EmuCoreD_SkipDraws(bool mustRun, uint32 vertices)
{
	if (!Enabled())
		return false;
	const auto& depthControl = LatteGPUState.contextNew.DB_DEPTH_CONTROL;
	const bool special = LatteGPUState.contextNew.GetSpecialStateValues()[8] != 0 || LatteGPUState.contextNew.GetSpecialStateValues()[5] != 0;
	std::array<Target*, 9> written;
	size_t count = 0;
	bool needed = mustRun || special;
	for (uint32 i = 0; i < 8; i++)
	{
		const LatteTextureView* view = LatteMRT::GetColorAttachment(i);
		if (!view)
			continue;
		Target& target = Find(view);
		needed |= !Write(target, false, PaintsAll(view->baseTexture, i, vertices), view->baseTexture->pitch, view->baseTexture->height);
		if (view->baseTexture->enableReadback || special)
		{
			needed = true;
			MarkUsed(target, true);
		}
		written[count++] = &target;
	}
	if (const LatteTextureView* view = LatteMRT::GetDepthAttachment())
	{
		Target& target = Find(view);
		// a needed picture drawn with this depth buffer needs its content, but goes on writing the same run
		bool depthUsed = needed || view->baseTexture->enableReadback;
		if (depthControl.get_STENCIL_ENABLE() || (depthControl.get_Z_ENABLE() && depthControl.get_Z_WRITE_ENABLE()) || special)
		{
			needed |= !Write(target, false, false, view->baseTexture->pitch, view->baseTexture->height);
			written[count++] = &target;
		}
		if (depthUsed)
		{
			needed = true;
			MarkUsed(target, true);
		}
	}
	if (needed || count == 0)
		return false;
	for (size_t i = 0; i < count; i++)
		written[i]->stale = true;
	NoteSourcesLeftOut(LatteSHRC_GetActivePixelShader(), LatteGPUState.contextNew.SQ_TEX_START_PS);
	NoteSourcesLeftOut(LatteSHRC_GetActiveVertexShader(), LatteGPUState.contextNew.SQ_TEX_START_VS);
	NoteSourcesLeftOut(LatteSHRC_GetActiveGeometryShader(), LatteGPUState.contextNew.SQ_TEX_START_GS);
	return true;
}
