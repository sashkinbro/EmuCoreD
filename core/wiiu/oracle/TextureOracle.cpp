// SPDX-License-Identifier: GPL-3.0-or-later
// The texture cache against a plain model of the memory. A made-up game streams textures the way real ones do: it writes
// them into a free place, lets the GPU copy them level by level to where they stay, moves them or only their smaller levels
// about, frees them and uses the memory again. Every texture that is then drawn must be what the memory of a console would
// hold. A development tool for the device's shell, never part of the app.
#include "Oracle.h"
#include "OracleRenderer.h"

#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/Core/LatteSurfaceCopy.h"
#include "Cafe/HW/Latte/Core/LatteTexture.h"
#include "Cafe/HW/Latte/Core/LatteTextureLoader.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "Cafe/HW/Latte/LatteAddrLib/LatteAddrLib.h"
#include "Cafe/HW/MMU/MMU.h"

#include <cstring>
#include <random>

void LatteTexture_updateTexturesForStage(LatteDecompilerShader* shaderContext, uint32 glBackendBaseTexUnit, _LatteRegisterSetTextureUnit* texRegBase);
void LatteTC_CleanupUnusedTextures();

namespace oracle
{
	namespace
	{
		using Latte::E_DIM;
		using Latte::E_GX2SURFFMT;
		using Latte::E_HWTILEMODE;

		constexpr MPTR kPool = 0x20000000;
		constexpr uint32 kSlotSize = 0x20000, kSlots = 48;

		uint32 BlockSize(E_GX2SURFFMT format) { return Latte::GetFormatBits(format) / 8; }
		uint32 InBlocks(E_GX2SURFFMT format, uint32 texels) { return Latte::IsCompressedFormat(format) ? (texels + 3) / 4 : texels; }

		// textures that keep their pixels here instead of on a GPU
		class StoredTexture : public LatteTexture
		{
		public:
			using LatteTexture::LatteTexture;
			void AllocateOnHost() override { levels.resize(GetSliceMipArraySize()); }
			std::vector<uint8>& Level(sint32 slice, sint32 mip)
			{
				auto& level = levels[GetSliceMipArrayIndex(slice, mip)];
				level.resize(Pitch(mip) * InBlocks(format, GetMipHeight(mip)));
				return level;
			}
			uint32 Pitch(sint32 mip) { return InBlocks(format, GetMipWidth(mip)) * BlockSize(format); }

		protected:
			LatteTextureView* CreateView(E_DIM viewDim, E_GX2SURFFMT viewFormat, sint32 firstMip, sint32 mipCount, sint32 firstSlice, sint32 sliceCount) override
			{
				return new LatteTextureView(this, firstMip, mipCount, firstSlice, sliceCount, viewDim, viewFormat);
			}

		private:
			std::vector<std::vector<uint8>> levels;
		};

		class StoringRenderer : public RulesOnlyRenderer
		{
		public:
			StoringRenderer() : RulesOnlyRenderer(false, false) {}
			LatteTextureView* bound = nullptr;

			LatteTexture* texture_createTextureEx(E_DIM dim, MPTR physAddress, MPTR physMipAddress, E_GX2SURFFMT format, uint32 width, uint32 height, uint32 depth, uint32 pitch, uint32 mipLevels, uint32 swizzle, E_HWTILEMODE tileMode, bool isDepth) override
			{
				return new StoredTexture(dim, physAddress, physMipAddress, format, width, height, depth, pitch, mipLevels, swizzle, tileMode, isDepth);
			}
			void texture_setLatteTexture(LatteTextureView* view, uint32 unit) override { bound = view; }
			void* texture_acquireTextureUploadBuffer(uint32 size) override { return malloc(size); }
			void texture_releaseTextureUploadBuffer(uint8* memory) override { free(memory); }
			TextureDecoder* texture_chooseDecodedFormat(E_GX2SURFFMT format, bool isDepth, E_DIM dim, uint32 width, uint32 height) override
			{
				if (format == E_GX2SURFFMT::BC1_UNORM)
					return TextureDecoder_BC1::getInstance();
				if (format == E_GX2SURFFMT::BC3_UNORM)
					return TextureDecoder_BC3::getInstance();
				return TextureDecoder_R8_G8_B8_A8::getInstance();
			}
			void texture_loadSlice(LatteTexture* texture, sint32 width, sint32 height, sint32 depth, void* pixels, sint32 slice, sint32 mip, uint32 size) override
			{
				auto& level = ((StoredTexture*)texture)->Level(slice, mip);
				memcpy(level.data(), pixels, std::min<size_t>(level.size(), size));
			}
			void texture_copyImageSubData(LatteTexture* src, sint32 srcMip, sint32 srcX, sint32 srcY, sint32 srcSlice, LatteTexture* dst, sint32 dstMip, sint32 dstX, sint32 dstY, sint32 dstSlice, sint32 width, sint32 height, sint32 slices) override
			{
				auto* from = (StoredTexture*)src;
				auto* to = (StoredTexture*)dst;
				const uint32 size = BlockSize(src->format), rows = InBlocks(src->format, height), bytes = InBlocks(src->format, width) * size;
				for (sint32 slice = 0; slice < slices; slice++)
				{
					const auto& in = from->Level(srcSlice + slice, srcMip);
					auto& out = to->Level(dstSlice + slice, dstMip);
					const uint32 inPitch = from->Pitch(srcMip), outPitch = to->Pitch(dstMip);
					for (uint32 y = 0; y < rows; y++)
						if ((y + 1) * inPitch <= in.size() && (y + 1) * outPitch <= out.size())
							memcpy(out.data() + y * outPitch, in.data() + y * inPitch, std::min({bytes, inPitch, outPitch}));
				}
			}
		};

		// one level of a texture where it lies in the memory
		struct Level
		{
			MPTR address;
			uint32 size, pitch, height; // in blocks
			E_HWTILEMODE tileMode;

			uint32 AddressOf(uint32 x, uint32 y, uint32 bytes, uint32 swizzle) const
			{
				if (Latte::TM_IsMacroTiled(tileMode))
					return address + LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiled(x, y, 0, 0, bytes * 8, pitch, height, 1, tileMode, false, (swizzle >> 8) & 1, (swizzle >> 9) & 3);
				return address + LatteAddrLib::ComputeSurfaceAddrFromCoordMicroTiled(x, y, 0, bytes * 8, pitch, height, tileMode, false);
			}
		};

		struct Texture
		{
			E_GX2SURFFMT format;
			uint32 width, height, mips, swizzle;
			MPTR base, smaller; // the first level, and all others

			Level At(uint32 mip) const
			{
				LatteAddrLib::AddrSurfaceInfo_OUT info;
				LatteAddrLib::GX2CalculateSurfaceInfo(format, width, height, 1, E_DIM::DIM_2D, Latte::E_GX2TILEMODE::TM_2D_TILED_THIN1, 0, mip, &info);
				Level level{};
				sint32 subSlice;
				LatteAddrLib::CalculateMipAndSliceAddr(base, smaller, format, width, height, 1, E_DIM::DIM_2D, E_HWTILEMODE::TM_2D_TILED_THIN1, swizzle, 0, mip, 0, &level.address, &level.size, &subSlice);
				level.pitch = info.pitch;
				level.height = info.height;
				level.tileMode = info.hwTileMode;
				return level;
			}
		};

		class Game
		{
		public:
			explicit Game(const Settings& settings) : m_random(settings.seed), m_settings(settings), m_console(kSlotSize * kSlots)
			{
				for (uint32 i = 0; i < kSlots; i++)
					m_free.push_back(kPool + i * kSlotSize);
				Write(kPool, kSlotSize * kSlots);
				m_renderer = new StoringRenderer();
				g_renderer.reset(m_renderer);
			}

			int Run()
			{
				const uint32 steps = m_settings.count ? m_settings.count : 20000;
				uint32 drawn = 0, wrong = 0;
				for (uint32 step = 0; step < steps; step++)
				{
					const uint32 what = UpTo(10);
					if (m_textures.empty() || (what < 3 && m_free.size() >= 4))
						Load();
					else if (what == 3 && m_free.size() >= 2)
						Move(m_textures[UpTo(m_textures.size())], true);
					else if (what == 4 && m_free.size() >= 1)
						Move(m_textures[UpTo(m_textures.size())], false);
					else if (what == 5 || m_free.size() < 4)
						Free(UpTo(m_textures.size()));
					else
					{
						drawn++;
						wrong += !Draw(m_textures[UpTo(m_textures.size())], step, wrong < m_settings.examples);
					}
					LatteGPUState.drawCallCounter++;
					if (UpTo(5) == 0)
					{
						LatteGPUState.frameCounter++;
						LatteGPUState.currentDrawCallTick += 16;
						LatteTC_CleanupUnusedTextures();
					}
				}
				printf("textures: %u drawn, %u differ from the console's memory\n", drawn, wrong);
				return wrong ? 1 : 0;
			}

		private:
			uint32 UpTo(size_t count) { return (uint32)(m_random() % count); }
			uint8* Console(MPTR address) { return m_console.data() + (address - kPool); }

			MPTR Take()
			{
				const uint32 i = UpTo(m_free.size());
				const MPTR address = m_free[i];
				m_free.erase(m_free.begin() + i);
				return address;
			}

			void Write(MPTR address, uint32 size)
			{
				for (uint32 i = 0; i < size; i += 8)
				{
					const uint64 value = m_random();
					memcpy(Console(address + i), &value, 8);
				}
				memcpy(memory_getPointerFromPhysicalOffset(address), Console(address), size);
			}

			void Copy(const Texture& from, const Texture& to, uint32 mip)
			{
				const Level in = from.At(mip), out = to.At(mip);
				const uint32 bytes = BlockSize(from.format), width = std::max(1u, from.width >> mip), height = std::max(1u, from.height >> mip);
				for (uint32 y = 0; y < InBlocks(from.format, height); y++)
					for (uint32 x = 0; x < InBlocks(from.format, width); x++)
						memcpy(Console(out.AddressOf(x, y, bytes, to.swizzle)), Console(in.AddressOf(x, y, bytes, from.swizzle)), bytes);
				const auto surface = [](const Texture& texture, const Level& level) {
					return LatteSurfaceCopyParam{level.address, texture.swizzle, texture.format, (sint32)level.height, level.pitch, E_DIM::DIM_2D, Latte::MakeGX2TileMode(level.tileMode), 0, 0};
				};
				LatteSurfaceCopy_copySurfaceNew(surface(from, in), surface(to, out), {0, 0, width, height});
			}

			void Load()
			{
				const E_GX2SURFFMT formats[] = {E_GX2SURFFMT::BC1_UNORM, E_GX2SURFFMT::BC3_UNORM, E_GX2SURFFMT::R8_G8_B8_A8_UNORM};
				Texture texture{};
				texture.format = m_settings.filter == "plain" ? formats[2] : m_settings.filter == "mixed" ? formats[UpTo(3)] : formats[UpTo(2)];
				const uint32 biggest = texture.format == formats[2] ? 2 : 4;
				texture.width = 32u << UpTo(biggest);
				texture.height = 32u << UpTo(biggest);
				texture.mips = std::bit_width(std::max(texture.width, texture.height));
				Texture file = texture;
				file.base = Take();
				file.smaller = Take();
				file.swizzle = UpTo(3) << 16;
				Write(file.base, file.At(0).size);
				Write(file.smaller, kSlotSize / 2);
				texture.base = Take();
				texture.smaller = Take();
				texture.swizzle = UpTo(3) << 16;
				for (uint32 mip = 0; mip < texture.mips; mip++)
					Copy(file, texture, mip);
				m_free.push_back(file.base);
				m_free.push_back(file.smaller);
				m_textures.push_back(texture);
			}

			void Move(Texture& texture, bool everything)
			{
				Texture to = texture;
				if (everything)
					to.base = Take();
				to.smaller = Take();
				for (uint32 mip = everything ? 0 : 1; mip < texture.mips; mip++)
					Copy(texture, to, mip);
				if (everything)
					m_free.push_back(texture.base);
				m_free.push_back(texture.smaller);
				texture = to;
			}

			void Free(uint32 index)
			{
				m_free.push_back(m_textures[index].base);
				m_free.push_back(m_textures[index].smaller);
				m_textures.erase(m_textures.begin() + index);
			}

			bool Draw(const Texture& texture, uint32 step, bool print)
			{
				_LatteRegisterSetTextureUnit unit{};
				const Level first = texture.At(0);
				unit.word0.set_DIM(E_DIM::DIM_2D).set_TILE_MODE(E_HWTILEMODE::TM_2D_TILED_THIN1).set_PITCH(first.pitch * (Latte::IsCompressedFormat(texture.format) ? 4 : 1) / 8 - 1).set_WIDTH(texture.width - 1);
				unit.word1.set_HEIGHT(texture.height - 1).set_DATA_FORMAT(Latte::GetHWFormat(texture.format));
				unit.word2.set_BASE_ADDRESS(texture.base >> 8);
				unit.word3.set_MIP_ADDRESS(texture.smaller >> 8);
				unit.word5.set_LAST_LEVEL(texture.mips - 1);
				m_shader.textureUnitListCount = 1;
				do
				{
					LatteGPUState.repeatTextureInitialization = false;
					LatteTexture_updateTexturesForStage(&m_shader, 0, &unit);
				} while (LatteGPUState.repeatTextureInitialization);

				auto* view = m_renderer->bound;
				auto* stored = (StoredTexture*)view->baseTexture;
				for (uint32 mip = 0; mip < texture.mips; mip++)
				{
					const Level level = texture.At(mip);
					const uint32 bytes = BlockSize(texture.format);
					const auto& pixels = stored->Level(view->firstSlice, view->firstMip + mip);
					for (uint32 y = 0; y < InBlocks(texture.format, std::max(1u, texture.height >> mip)); y++)
						for (uint32 x = 0; x < InBlocks(texture.format, std::max(1u, texture.width >> mip)); x++)
							if (memcmp(pixels.data() + y * stored->Pitch(view->firstMip + mip) + x * bytes, Console(level.AddressOf(x, y, bytes, texture.swizzle)), bytes) != 0)
							{
								if (print)
									printf("step %u: %08x, smaller levels %08x, %ux%u format %04x, level %u at %08x: block %u,%u is wrong\n", step, texture.base, texture.smaller, texture.width, texture.height, (uint32)texture.format, mip, level.address, x, y);
								return false;
							}
				}
				return true;
			}

			std::mt19937_64 m_random;
			const Settings& m_settings;
			std::vector<uint8> m_console; // the memory as it would be on the console
			std::vector<MPTR> m_free;
			std::vector<Texture> m_textures;
			StoringRenderer* m_renderer;
			LatteDecompilerShader m_shader{LatteConst::ShaderType::Pixel};
		};
	} // namespace

	int RunTextures(const Settings& settings)
	{
		memory_init();
		memory_mapForCurrentTitle();
		LatteGPUState.frameCounter = 100;
		static Game* game = new Game(settings);
		return game->Run();
	}
} // namespace oracle
