// SPDX-License-Identifier: GPL-3.0-or-later
// Which clears and draws are left out because nobody sees them. A made-up frame clears, draws, samples and shows pictures,
// some of different sizes at one address, and is repeated as a game does. It runs once whole and once without what
// bridge/HiddenScreen.h leaves out: everything that is shown must be the same. A development tool for the device's shell,
// never part of the app.
#include "Oracle.h"

#include "bridge/HiddenScreen.h"

#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteCachedFBO.h"
#include "Cafe/HW/Latte/Core/LatteTexture.h"

#include <random>

namespace oracle
{
	namespace
	{
		constexpr MPTR kMemory = 0x20000000;
		constexpr uint32 kBuffers = 5, kDepth = kBuffers - 1; // the last one is the depth buffer
		constexpr uint32 kSizes[][2] = {{864, 480}, {1280, 720}};

		class PlainTexture : public LatteTexture
		{
		public:
			using LatteTexture::LatteTexture;
			void AllocateOnHost() override {}

		protected:
			LatteTextureView* CreateView(Latte::E_DIM viewDim, Latte::E_GX2SURFFMT viewFormat, sint32 firstMip, sint32 mipCount, sint32 firstSlice, sint32 sliceCount) override
			{
				return new LatteTextureView(this, firstMip, mipCount, firstSlice, sliceCount, viewDim, viewFormat, false);
			}
		};

		// What the small picture covers, and what only the large one does
		struct Content
		{
			uint64 part[2] = {};
			bool operator==(const Content&) const = default;
		};
		using Memory = std::array<Content, kBuffers>;

		enum class Kind { Clear, Draw, Show };
		struct Step
		{
			Kind kind;
			uint32 buffer, size, source; // source: the buffer that a draw samples, kDepth for none
			bool depth;
		};

		uint64 Mix(uint64 a, uint64 b) { return (a ^ b) * 0x9E3779B97F4A7C15ull + 1; }

		void Run(const Step& step, uint64 value, Memory& memory)
		{
			for (uint32 part = 0; part <= step.size; part++)
			{
				uint64& target = memory[step.buffer].part[part];
				if (step.kind == Kind::Clear)
					target = value;
				else if (step.kind == Kind::Draw)
				{
					uint64& depth = memory[kDepth].part[part];
					target = Mix(target, value);
					if (step.source != kDepth)
						target = Mix(target, memory[step.source].part[part]);
					if (step.depth)
					{
						target = Mix(target, depth);
						depth = Mix(depth, value);
					}
				}
			}
		}
	} // namespace

	int RunHidden(const Settings& settings)
	{
		std::mt19937_64 random(settings.seed);
		auto below = [&](uint32 n) { return (uint32)(random() % n); };
		const uint32 scenes = settings.count ? settings.count : 2000;
		uint32 wrong = 0;
		uint64 leftOut = 0, all = 0;
		LatteGPUState.frameCounter = 1000;
		for (uint32 scene = 0; scene < scenes; scene++)
		{
			// every scene has its own memory: nothing learned from the last one may count
			LatteTextureView* views[kBuffers][2];
			std::vector<std::unique_ptr<PlainTexture>> textures;
			std::vector<std::unique_ptr<LatteTextureView>> ownViews;
			const MPTR memory = kMemory + scene * 0x1000 * kBuffers;
			for (uint32 buffer = 0; buffer < kBuffers; buffer++)
				for (uint32 size = 0; size < 2; size++)
				{
					const auto format = buffer == kDepth ? Latte::E_GX2SURFFMT::D24_S8_UNORM : Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM;
					textures.push_back(std::make_unique<PlainTexture>(Latte::E_DIM::DIM_2D, memory + buffer * 0x1000, MPTR_NULL, format, kSizes[size][0], kSizes[size][1], 1, kSizes[size][0], 1, 0, Latte::E_HWTILEMODE::TM_2D_TILED_THIN1, buffer == kDepth));
					ownViews.push_back(std::make_unique<LatteTextureView>(textures.back().get(), 0, 1, 0, 1, Latte::E_DIM::DIM_2D, format, false));
					views[buffer][size] = ownViews.back().get();
				}

			std::vector<Step> steps;
			const uint32 count = 4 + below(12);
			for (uint32 i = 0; i < count; i++)
			{
				const uint32 what = below(10);
				Step step{what < 4 ? Kind::Clear : what < 9 ? Kind::Draw : Kind::Show, 0, below(2), kDepth, false};
				step.buffer = step.kind == Kind::Clear ? below(kBuffers) : below(kDepth);
				if (step.kind == Kind::Draw)
				{
					step.depth = below(3) != 0;
					if (const uint32 source = below(kDepth * 2); source < kDepth && source != step.buffer)
						step.source = source;
				}
				steps.push_back(step);
			}
			steps.push_back({Kind::Show, below(kDepth), below(2), kDepth, false});

			Memory whole{}, thinned{};
			bool sceneWrong = false;
			for (uint32 frame = 0; frame < 80; frame++)
			{
				LatteGPUState.frameCounter++;
				for (uint32 i = 0; i < steps.size(); i++)
				{
					const Step& step = steps[i];
					const uint64 value = Mix(scene * 0x10000 + frame, i);
					Run(step, value, whole);
					const LatteTexture* texture = views[step.buffer][step.size]->baseTexture;
					bool skip = false;
					if (step.kind == Kind::Show)
					{
						EmuCoreD_NoteShown(texture->physAddress);
						for (uint32 part = 0; part <= step.size; part++)
							sceneWrong |= whole[step.buffer].part[part] != thinned[step.buffer].part[part];
						continue;
					}
					if (step.kind == Kind::Clear)
						skip = EmuCoreD_SkipClear(texture->physAddress, texture->pitch, texture->height);
					else
					{
						LatteMRT::SetColorAttachment(0, views[step.buffer][step.size]);
						LatteMRT::SetDepthAndStencilAttachment(step.depth ? views[kDepth][step.size] : nullptr, step.depth);
						auto& depthControl = LatteGPUState.contextNew.DB_DEPTH_CONTROL;
						depthControl.set_Z_ENABLE(step.depth);
						depthControl.set_Z_WRITE_ENABLE(step.depth);
						skip = EmuCoreD_SkipDraws(false, 36);
						if (step.source != kDepth)
							(skip ? EmuCoreD_NoteUseLeftOut : EmuCoreD_NoteTextureUse)(views[step.source][0]->baseTexture->physAddress);
					}
					all++;
					leftOut += skip;
					if (!skip)
						Run(step, value, thinned);
				}
			}
			LatteMRT::SetColorAttachment(0, nullptr);
			LatteMRT::SetDepthAndStencilAttachment(nullptr, false);
			if (sceneWrong && ++wrong <= settings.examples)
			{
				printf("scene %u:", scene);
				for (const Step& step : steps)
					printf(" %s %u%s%s%s;", step.kind == Kind::Clear ? "clear" : step.kind == Kind::Draw ? "draw" : "show", step.buffer, step.size ? "L" : "s", step.depth ? " +depth" : "", step.source != kDepth ? fmt::format(" from {}", step.source).c_str() : "");
				printf("\n");
			}
		}
		printf("hidden: %u of %u scenes show something else, %llu of %llu steps left out\n", wrong, scenes, (unsigned long long)leftOut, (unsigned long long)all);
		return wrong != 0;
	}
} // namespace oracle
