// SPDX-License-Identifier: GPL-3.0-or-later
// Copies between surfaces of all tile modes in memory, compared with the address computation of every single pixel.
// A development tool for the device's shell, never part of the app.
#include "Oracle.h"

#include "Cafe/HW/Latte/LatteAddrLib/LatteAddrLib.h"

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

	int RunCopies(const Settings& settings)
	{
		constexpr size_t SIZE = 8 * 1024 * 1024;
		std::vector<uint8> in(SIZE), expected(SIZE), out(SIZE);
		std::mt19937_64 random(settings.seed);
		for (size_t i = 0; i < SIZE; i += 8)
		{
			const uint64 value = random();
			memcpy(in.data() + i, &value, 8);
		}
		const auto upTo = [&](uint32 count) { return (uint32)(random() % count); };
		const uint32 count = settings.count ? settings.count : 1000;
		uint32 different = 0;
		for (uint32 i = 0; i < count; i++)
		{
			const uint32 bpp = 8u << upTo(5);
			const auto slice = [&]() { return Slice{(upTo(8) + 1) * 32, (upTo(4) + 1) * 64, upTo(6), upTo(8) << 8, upTo(17)}; };
			const Slice src = slice(), dst = slice();
			uint32 width = upTo(std::min(src.pitch, dst.pitch)) + 1, height = upTo(std::min(src.height, dst.height)) + 1;
			if (upTo(2))
				width = (width + 7) & ~7, height = (height + 7) & ~7;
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
		return different ? 1 : 0;
	}
} // namespace oracle
