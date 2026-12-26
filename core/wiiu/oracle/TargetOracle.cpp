// SPDX-License-Identifier: GPL-3.0-or-later
// Which draws may stay in the open render pass. A made-up frame draws into random sets of targets, once target by target
// and once as the renderer does with Latte_CanStayInPass. All pictures must be equal afterwards, and no draw may see a
// pass of another size. A development tool for the device's shell, never part of the app.
#include "Oracle.h"

#include "Cafe/HW/Latte/Core/LatteOpenTargets.h"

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

		uint64 Drawn(uint64 before, uint64 draw) { return (before ^ draw) * 0x9E3779B97F4A7C15ull + 1; }
	} // namespace

	int RunTargets(const Settings& settings)
	{
		std::mt19937_64 random(settings.seed);
		auto below = [&](uint32 n) { return (uint32)(random() % n); };
		const uint32 frames = settings.count ? settings.count : 20000;
		uint64 draws = 0, passesBefore = 0, passesNow = 0;
		uint32 wrong = 0;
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
