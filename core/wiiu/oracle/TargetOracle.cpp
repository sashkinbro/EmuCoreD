// SPDX-License-Identifier: GPL-3.0-or-later
// Which draws may stay in the open render pass. A made-up frame draws into random sets of targets, once target by target
// and once as the renderer does with Latte_CanStayInPass. All pictures must be equal afterwards, and no draw may see a
// pass of another size. A development tool for the device's shell, never part of the app.
#include "Oracle.h"

#include "Cafe/HW/Latte/Core/LatteOpenTargets.h"
#include "Cafe/HW/Latte/Core/LatteTargetSync.h"

#include <random>

namespace oracle
{
	namespace
	{
		constexpr uint32 kPictures = 6, kDepths = 3;
		struct Picture
		{
			uint32 size;
			uint64 content;
		};

		struct Image
		{
			sint32 width, height, scale;
			void GetSize(sint32& w, sint32& h, sint32 mip) const { w = std::max(1, width >> mip), h = std::max(1, height >> mip); }
			void GetEffectiveSize(sint32& w, sint32& h, sint32 mip) const { w = std::max(1, width * scale >> mip), h = std::max(1, height * scale >> mip); }
		};

		// A frame of passes that sample what earlier ones have drawn, done as the renderer does with LatteTargetSync. Nothing
		// may be sampled or drawn over before a barrier has made it visible, and no barrier may stand in an open pass. When the
		// frame comes again, no pass is split any more
		uint32 WrongBarriers(std::mt19937_64& random)
		{
			auto below = [&](uint32 n) { return (uint32)(random() % n); };
			struct Drawn
			{
				LatteTargetSync::Target sync;
				bool hidden{}, vertexHidden{}, sampled{}; // since the last barrier
			} pictures[6];
			struct Draw { uint32 target; sint32 byPixel, byVertex; };
			std::vector<Draw> frame(below(24) + 2);
			for (Draw& draw : frame)
			{
				draw = {below(6), (sint32)below(9) - 3, below(4) ? -1 : (sint32)below(6)};
				if (&draw != frame.data() && below(3))
					draw.target = (&draw)[-1].target;
			}
			LatteTargetSync sync;
			uint32 wrong = 0;
			sint32 open = -1;
			auto barrier = [&](bool forVertexShaders) {
				wrong += open >= 0;
				sync.Barrier(forVertexShaders);
				for (Drawn& picture : pictures)
				{
					picture.hidden = picture.sampled = false;
					if (forVertexShaders)
						picture.vertexHidden = false;
				}
			};
			auto end = [&] {
				if (open >= 0)
				{
					sync.End(pictures[open].sync);
					pictures[open].hidden = pictures[open].vertexHidden = true;
				}
				open = -1;
			};
			for (uint32 time = 0; time < 8; time++)
			{
				for (const Draw& draw : frame)
				{
					auto each = [&](auto&& f) {
						if (draw.byPixel >= 0 && draw.byPixel != (sint32)draw.target)
							f(pictures[draw.byPixel], false);
						if (draw.byVertex >= 0 && draw.byVertex != (sint32)draw.target)
							f(pictures[draw.byVertex], true);
					};
					bool another = open != (sint32)draw.target;
					if (!another)
					{
						each([&](Drawn& picture, bool byVertexShader) {
							if (!sync.NeedsBarrier(picture.sync, byVertexShader))
								return;
							sync.SampledLate(picture.sync, byVertexShader);
							another = true;
						});
						wrong += another && time >= 6;
					}
					if (another)
						end();
					bool needed = false, vertexNeeded = false;
					each([&](Drawn& picture, bool byVertexShader) {
						sync.Sampled(picture.sync);
						if (sync.NeedsBarrier(picture.sync, byVertexShader))
							needed = true, vertexNeeded |= byVertexShader;
					});
					if (needed)
						barrier(vertexNeeded);
					if (another)
					{
						bool forVertexShaders;
						needed = sync.NeedsEarlyBarrier(forVertexShaders);
						needed |= sync.Begin(pictures[draw.target].sync);
						if (needed)
							barrier(forVertexShaders);
						// the reads of the draw come after the barriers
						each([&](Drawn& picture, bool) { sync.Sampled(picture.sync); });
						open = draw.target;
						wrong += pictures[open].hidden || pictures[open].sampled;
					}
					each([&](Drawn& picture, bool byVertexShader) {
						wrong += byVertexShader ? picture.vertexHidden : picture.hidden;
						picture.sampled = true;
					});
				}
				end();
			}
			return wrong;
		}

		uint64 Drawn(uint64 before, uint64 draw) { return (before ^ draw) * 0x9E3779B97F4A7C15ull + 1; }
	} // namespace

	int RunTargets(const Settings& settings)
	{
		std::mt19937_64 random(settings.seed);
		auto below = [&](uint32 n) { return (uint32)(random() % n); };
		const uint32 frames = settings.count ? settings.count : 20000;
		uint64 draws = 0, passesBefore = 0, passesNow = 0;
		uint32 wrong = 0;
		// A pass with the depth buffer alone has to put everything where the pass with the picture does, whatever the scale,
		// and also when the second image is the one with whole tiles.
		for (uint32 i = 0; i < 1000; i++)
		{
			const Image picture{(sint32)below(1920) + 16, (sint32)below(1088) + 16, (sint32)below(3) + 1};
			const Image depth{picture.width, below(2) ? picture.height : (picture.height + 15) & ~15, picture.scale};
			LattePassSize both, alone;
			both.Add(picture, 0);
			both.Add(depth, 0);
			alone.Add(depth, 0);
			if (alone.drawnHeight != alone.height * picture.scale || both.drawnHeight != both.height * picture.scale || both.height != picture.height || alone.IsResized() != (picture.scale != 1))
				wrong++;
		}
		// A game that takes the next layout of the eight in every frame: what was drawn must never be read from memory again,
		// in whichever of the two images it is sampled. In a layout that nothing was drawn in it must
		struct LaidOut { uint32 swizzle, lastRenderTargetSwizzle; };
		for (uint32 i = 0; i < 1000; i++)
		{
			LaidOut whole{below(8) << 8, 0}, exact{below(8) << 8, 0};
			for (uint32 frame = 0; frame < 24; frame++)
			{
				const uint32 layout = (frame * 3 + i) % 8 << 8;
				const bool twoImages = below(4) != 0;
				Latte_DrawnInLayout(whole, twoImages ? exact : whole, layout | below(256));
				if (!Latte_HasLayout(twoImages ? exact : whole, layout) || (twoImages && below(2) && !Latte_HasLayout(whole, layout)))
					wrong++;
				LaidOut other{layout, layout};
				if (Latte_HasLayout(other, (layout + 0x100) & kLatteLayoutBits))
					wrong++;
			}
		}
		// A draw whose shaders still compile is left out of a picture that is made in every frame, never of one that is drawn
		// once: it would stay without the draw for good
		for (uint32 i = 0; i < 1000; i++)
		{
			const uint32 takeTurns = below(4) + 1, start = random() >> 32;
			LatteFramesInRow steady, once, rare;
			for (uint32 frame = 0; frame < 64; frame++)
			{
				const uint32 now = start + frame; // the counter may pass its end
				const bool isDrawn = frame % takeTurns == 0;
				if (isDrawn && steady.IsSteady(now) != (frame / takeTurns >= 8))
					wrong++;
				const uint32 draws = isDrawn ? below(3) + 1 : 0;
				for (uint32 draw = 0; draw < draws; draw++)
					steady.Note(now);
				if (frame < i % 8)
					once.Note(now);
				if (frame % 5 == 0)
					rare.Note(now);
				if (once.IsSteady(now) || rare.IsSteady(now))
					wrong++;
			}
			if (steady.IsSteady(start + 63 + 8))
				wrong++;
		}
		// Only a frame after a nearly empty one is the start of a scene. Draws that were left out count too, or each frame of a
		// scene that still compiles would be a start
		for (uint32 i = 0; i < 1000; i++)
		{
			LatteSceneStart scene;
			uint32 counter = random() >> 32, before = 0;
			scene.NextFrame(counter);
			scene.NextFrame(counter);
			for (uint32 frame = 0; frame < 32; frame++)
			{
				if (scene.IsStart() != (before < 64))
					wrong++;
				before = below(130);
				const uint32 leftOut = below(before + 1);
				counter += before - leftOut;
				for (uint32 draw = 0; draw < leftOut; draw++)
					scene.NoteLeftOut();
				scene.NextFrame(counter);
			}
		}
		// With the skipped targets a shader writes all of them up to its last one, and it gets none that it writes itself
		for (uint32 written = 0; written < 256; written++)
		{
			const uint32 skipped = Latte_SkippedTargets(written), all = skipped | written;
			if ((skipped & written) != 0 || (all & (all + 1)) != 0 || all >= 2 * std::max(written, 1u))
				wrong++;
		}
		// The waits for one long compile after the other end after three seconds and come back in play
		for (uint32 i = 0; i < 1000; i++)
		{
			LatteCompileWaits waits;
			const uint64 start = random() >> 8, each = below(400000) + 1000;
			uint64 now = start;
			while (waits.MayWait(now))
			{
				waits.Waited(now, now + each);
				now += each;
			}
			if (now - start < LatteCompileWaits::kMostUs || now - start > LatteCompileWaits::kMostUs + each || waits.MayWait(now) || !waits.MayWait(now + 100000))
				wrong++;
			waits.MayWait(now += 100'000'000);
			waits.Waited(now, now + LatteCompileWaits::kMostUs - 1000);
			if (!waits.MayWait(now + LatteCompileWaits::kMostUs - 1000))
				wrong++;
		}
		for (uint32 i = 0; i < frames; i++)
			wrong += WrongBarriers(random) != 0;
		for (uint32 frame = 0; frame < frames; frame++)
		{
			Picture direct[kPictures + kDepths], staying[kPictures + kDepths];
			for (uint32 i = 0; i < std::size(direct); i++)
				direct[i] = staying[i] = {below(4) ? 2u : 1u, random()};
			LatteTargetSet open, last;
			bool isOpen = false;
			bool frameWrong = false;
			for (uint32 draw = 0; draw < 40; draw++)
			{
				LatteTargetSet wanted;
				uint32 size = ~0u;
				for (uint32 i = 0; i < 3; i++)
				{
					if (below(3) == 0)
						continue;
					const uint32 picture = below(5) ? i : i + 3;
					wanted.color[i] = &staying[picture];
					size = std::min(size, staying[picture].size);
				}
				if (below(4))
				{
					const uint32 depth = kPictures + (below(6) ? 0 : below(kDepths));
					wanted.depth = &staying[depth];
					wanted.stencil = below(8) != 0;
					size = std::min(size, staying[depth].size);
				}
				if (size == ~0u && below(4))
					continue;
				wanted.width = wanted.height = size == ~0u ? 0 : size;
				const uint64 value = random();
				draws++;

				// target by target
				for (const void* target : wanted.color)
					if (target)
						direct[(const Picture*)target - staying].content = Drawn(direct[(const Picture*)target - staying].content, value);
				if (wanted.depth)
					direct[(const Picture*)wanted.depth - staying].content = Drawn(direct[(const Picture*)wanted.depth - staying].content, value + wanted.stencil);
				if (memcmp(&last, &wanted, sizeof(wanted)) != 0)
					passesBefore++;
				last = wanted;

				// as the renderer does
				LatteExtraTargets extra;
				if (!isOpen || !Latte_CanStayInPass(open, wanted, extra))
				{
					open = wanted;
					isOpen = true;
					extra = {};
					passesNow++;
				}
				if (LatteExtraTargets::FromBits(extra.Bits()).Bits() != extra.Bits() || open.width != wanted.width)
					frameWrong = true;
				for (uint32 i = 0; i < 8; i++)
					if (open.color[i] && !(extra.color & (1u << i)))
						staying[(const Picture*)open.color[i] - staying].content = Drawn(staying[(const Picture*)open.color[i] - staying].content, value);
				if (open.depth && !extra.depth)
					staying[(const Picture*)open.depth - staying].content = Drawn(staying[(const Picture*)open.depth - staying].content, value + open.stencil);
				if (below(12) == 0)
					isOpen = false; // a copy or a clear ends the pass
			}
			for (uint32 i = 0; i < std::size(direct); i++)
				frameWrong |= direct[i].content != staying[i].content;
			if (frameWrong && ++wrong <= settings.examples)
				printf("frame %u differs\n", frame);
		}
		printf("targets: %u of %u frames differ, %llu draws, %llu passes instead of %llu\n", wrong, frames, (unsigned long long)draws, (unsigned long long)passesNow, (unsigned long long)passesBefore);
		return wrong != 0;
	}
} // namespace oracle
