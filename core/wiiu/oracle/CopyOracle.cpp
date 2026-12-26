// SPDX-License-Identifier: GPL-3.0-or-later
// Copies between surfaces of all tile modes in memory, compared with the address computation of every single pixel.
// A development tool for the device's shell, never part of the app.
#include "Oracle.h"

#include "Cafe/HW/Latte/LatteAddrLib/LatteAddrLib.h"
#include "Cafe/HW/MMU/MMU.h"
#include "Cafe/OS/libs/gx2/GX2_TilingAperture.h"

#include <chrono>
#include <cstring>
#include <random>

void gx2SurfaceCopySoftware(
	uint8* inputData, sint32 surfSrcHeight, sint32 srcPitch, sint32 srcDepth, uint32 srcSlice, uint32 srcSwizzle, uint32 srcHwTileMode,
	uint8* outputData, sint32 surfDstHeight, sint32 dstPitch, sint32 dstDepth, uint32 dstSlice, uint32 dstSwizzle, uint32 dstHwTileMode,
	uint32 copyWidth, uint32 copyHeight, uint32 copyBpp);

namespace oracle
{
	namespace
	{
		struct Slice
		{
			uint32 height, pitch, slice, swizzle, tileMode;

			uint32 AddressOf(uint32 x, uint32 y, uint32 bpp) const
			{
				const uint32 mode = tileMode == 16 ? 0 : tileMode;
				if (mode <= 1)
					return LatteAddrLib::ComputeSurfaceAddrFromCoordLinear(x, y, slice, 0, bpp, pitch, height, 1);
				if (mode <= 3)
					return LatteAddrLib::ComputeSurfaceAddrFromCoordMicroTiled(x, y, slice, bpp, pitch, height, (Latte::E_HWTILEMODE)mode, false);
				return LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiled(x, y, slice, 0, bpp, pitch, height, 1, (Latte::E_HWTILEMODE)mode, false, (swizzle >> 8) & 1, (swizzle >> 9) & 3);
			}
		};

		void CopyPixels(const uint8* in, const Slice& src, uint8* out, const Slice& dst, uint32 width, uint32 height, uint32 bpp)
		{
			for (uint32 y = 0; y < height; y++)
				for (uint32 x = 0; x < width; x++)
					memcpy(out + dst.AddressOf(x, y, bpp), in + src.AddressOf(x, y, bpp), bpp / 8);
		}

		void Copy(uint8* in, const Slice& src, uint8* out, const Slice& dst, uint32 width, uint32 height, uint32 bpp)
		{
			gx2SurfaceCopySoftware(in, src.height, src.pitch, 1, src.slice, src.swizzle, src.tileMode, out, dst.height, dst.pitch, 1, dst.slice, dst.swizzle, dst.tileMode, width, height, bpp);
		}

		template<typename F>
		double Milliseconds(F&& f)
		{
			const auto start = std::chrono::steady_clock::now();
			f();
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		}
	}

	// a level of a texture that a game opens as a linear picture, there and back
	static uint32 RunApertures(const Settings& settings)
	{
		using Format = Latte::E_GX2SURFFMT;
		constexpr uint32 kFirst = 0x20000000, kSmaller = 0x20800000, kLinear = 0x21000000, kSize = 0x400000;
		memory_init();
		memory_mapForCurrentTitle();
		std::mt19937_64 random(settings.seed);
		const auto upTo = [&](uint32 count) { return (uint32)(random() % count); };
		const auto fill = [&](uint32 address) {
			for (uint32 i = 0; i < kSize; i += 8)
				*(uint64*)memory_getPointerFromVirtualOffset(address + i) = random();
		};
		uint32 different = 0;
		constexpr uint32 kCount = 300;
		for (uint32 i = 0; i < kCount; i++)
		{
			constexpr Format formats[] = {Format::R8_G8_B8_A8_UNORM, Format::R5_G6_B5_UNORM, Format::R16_G16_B16_A16_FLOAT, Format::BC1_UNORM, Format::BC3_UNORM, Format::R8_UNORM};
			const Format format = formats[upTo(6)];
			const uint32 texels = Latte::IsCompressedFormat(format) ? 4 : 1;
			GX2Surface surface{};
			surface.dim = Latte::E_DIM::DIM_2D;
			surface.width = upTo(256 * texels) + 1;
			surface.height = upTo(256 * texels) + 1;
			surface.depth = 1;
			surface.numLevels = std::bit_width((uint32)std::max<uint32>(surface.width, surface.height));
			surface.format = format;
			surface.resFlag = 1;
			surface.tileMode = upTo(3) == 0 ? Latte::E_GX2TILEMODE::TM_1D_TILED_THIN1 : Latte::E_GX2TILEMODE::TM_2D_TILED_THIN1;
			GX2::GX2CalcSurfaceSizeAndAlignment(&surface);
			surface.swizzle = 0;
			surface.imagePtr = kFirst;
			surface.mipPtr = kSmaller;
			GX2::TilingAperture aperture{};
			aperture.addr = kLinear;
			aperture.surface = surface;
			aperture.mipLevel = upTo(std::min<uint32>(surface.numLevels, 4));
			LatteAddrLib::AddrSurfaceInfo_OUT info{};
			GX2::GX2CalculateSurfaceInfo(&surface, aperture.mipLevel, &info);
			const Slice level{info.height, info.pitch, 0, 0, (uint32)info.hwTileMode};
			const uint32 bpp = info.bpp, tiled = aperture.mipLevel == 0 ? kFirst : aperture.mipLevel == 1 ? kSmaller : kSmaller + (uint32)surface.mipOffset[aperture.mipLevel - 1];
			const uint32 width = (std::max<uint32>(surface.width >> aperture.mipLevel, 1) + texels - 1) / texels, height = (std::max<uint32>(surface.height >> aperture.mipLevel, 1) + texels - 1) / texels;
			fill(kFirst);
			fill(kSmaller);
			fill(kLinear);
			std::vector<uint8> first(kSize);
			memcpy(first.data(), memory_getPointerFromVirtualOffset(kFirst), kSize);
			const uint32 otherX = bpp == 8 ? 8 : 0, otherY = bpp == 8 ? 2 : 0; // bytes lie in another order there
			const auto isSame = [&] {
				for (uint32 y = 0; y < height; y++)
					for (uint32 x = 0; x < width; x++)
						if (memcmp(memory_getPointerFromVirtualOffset(tiled + level.AddressOf(x, y, bpp)), memory_getPointerFromVirtualOffset(kLinear + ((y ^ otherY) * info.pitch + (x ^ otherX)) * bpp / 8), bpp / 8) != 0)
							return false;
				return true;
			};
			GX2::GX2TilingAperture_RetileTextureAsync(&aperture, false);
			const bool isRead = isSame();
			fill(kLinear);
			GX2::GX2TilingAperture_RetileTextureAsync(&aperture, true);
			const bool isWritten = isSame();
			const bool isFirstLeft = aperture.mipLevel == 0 || memcmp(first.data(), memory_getPointerFromVirtualOffset(kFirst), kSize) == 0;
			if (isRead && isWritten && isFirstLeft)
				continue;
			if (different++ < settings.examples)
				printf("  DIFFERENT: aperture %ux%u, format %04x, tile mode %u, level %u:%s%s%s\n", (uint32)surface.width, (uint32)surface.height, (uint32)format, (uint32)info.hwTileMode, aperture.mipLevel, isRead ? "" : " opened wrong", isWritten ? "" : " closed wrong", isFirstLeft ? "" : " the first level is spoiled");
		}
		printf("%s apertures %u, %u differ\n", different ? "DIFFERENT" : "same", kCount, different);
		return different;
	}

	int RunCopies(const Settings& settings)
	{
		const uint32 wrongApertures = RunApertures(settings);
		constexpr size_t SIZE = 8 * 1024 * 1024;
		std::vector<uint8> in(SIZE), expected(SIZE), out(SIZE);
		std::mt19937_64 random(settings.seed);
		for (size_t i = 0; i < SIZE; i += 8)
		{
			const uint64 value = random();
			memcpy(in.data() + i, &value, 8);
		}
		const auto upTo = [&](uint32 count) { return (uint32)(random() % count); };
		const uint32 count = settings.count ? settings.count : 3000;
		uint32 different = 0;
		for (uint32 i = 0; i < count; i++)
		{
			const uint32 bpp = 8u << upTo(5);
			const auto slice = [&]() {
				Slice s{(upTo(8) + 1) * 32, (upTo(4) + 1) * 64, upTo(6), upTo(8) << 8, upTo(17)};
				if (s.tileMode < 4 || s.tileMode == 16) // small mip levels are never macro tiled, and linear ones can have any size
				{
					const uint32 step = s.tileMode == 2 || s.tileMode == 3 ? 8 : 1;
					if (upTo(2))
						s.height = (upTo(64 / step) + 1) * step, s.pitch = (upTo(128 / step) + 1) * step;
				}
				return s;
			};
			const Slice src = slice();
			Slice dst = slice();
			if (upTo(4) == 0) // the same layout, as when a texture moves
				dst.tileMode = src.tileMode, dst.slice = src.slice, dst.height = src.height, dst.pitch = src.pitch;
			uint32 width = upTo(std::min(src.pitch, dst.pitch)) + 1, height = upTo(std::min(src.height, dst.height)) + 1;
			if (upTo(2))
				width = std::min((width + 7) & ~7, std::min(src.pitch, dst.pitch)), height = std::min((height + 7) & ~7, std::min(src.height, dst.height));
			std::fill(expected.begin(), expected.end(), 0);
			std::fill(out.begin(), out.end(), 0);
			CopyPixels(in.data(), src, expected.data(), dst, width, height, bpp);
			Copy(in.data(), src, out.data(), dst, width, height, bpp);
			if (expected == out)
				continue;
			if (different++ < settings.examples)
				printf("  DIFFERENT: %u bits, %ux%u, tile mode %u -> %u, slice %u -> %u, swizzle %x -> %x, pitch %u -> %u\n", bpp, width, height, src.tileMode, dst.tileMode, src.slice, dst.slice, src.swizzle, dst.swizzle, src.pitch, dst.pitch);
		}
		printf("%s copies %u, %u differ\n", different ? "DIFFERENT" : "same", count, different);
		for (const auto& [from, to] : {std::pair{4u, 4u}, {4u, 0u}, {0u, 4u}, {2u, 4u}})
		{
			for (uint32 bpp : {32u, 64u})
			{
				const Slice src{512, 512, 0, 0, from}, dst{512, 512, 0, 0x300, to};
				const double pixels = Milliseconds([&] { CopyPixels(in.data(), src, expected.data(), dst, 512, 512, bpp); });
				const double tiles = Milliseconds([&] { Copy(in.data(), src, out.data(), dst, 512, 512, bpp); });
				printf("  512x512, %u bits, tile mode %u -> %u: %.2f ms by pixels, %.2f ms\n", bpp, from, to, pixels, tiles);
			}
		}
		return different || wrongApertures ? 1 : 0;
	}
} // namespace oracle
