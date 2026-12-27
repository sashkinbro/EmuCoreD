// Cemu commit 9cac875 ("GX2: Rework tiling aperture"), newer than the pinned core: a game that opens a texture for the
// processor no longer stops while it is rearranged, and several can be open at once. Licence as upstream: MPL-2.0.
// GX2.cpp calls GX2ApertureInit and GX2ApertureShutdown, see bridge/Runtime.cmake.
#include "Cafe/OS/common/OSCommon.h"
#include "GX2.h"
#include "GX2_Resource.h"
#include "GX2_TilingAperture.h"
#include "Cafe/HW/Latte/LatteAddrLib/LatteAddrLib.h"
#include "Cafe/HW/Latte/Core/LatteAsyncCommands.h"
#include "bridge/SavedValues.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "util/helpers/StateHasher.h"

// GX2_Surface_Copy.cpp
void gx2SurfaceCopySoftware(
	uint8* inputData, sint32 surfSrcHeight, sint32 srcPitch, sint32 srcDepth, uint32 srcSlice, uint32 srcSwizzle, uint32 srcHwTileMode,
	uint8* outputData, sint32 surfDstHeight, sint32 dstPitch, sint32 dstDepth, uint32 dstSlice, uint32 dstSwizzle, uint32 dstHwTileMode,
	uint32 copyWidth, uint32 copyHeight, uint32 copyBpp);

#define GX2_MAX_ACTIVE_TILING_APERTURES	(32)

namespace GX2
{
	std::mutex s_apertureMtx;
	TilingAperture s_tilingApertures[GX2_MAX_ACTIVE_TILING_APERTURES];
	uint32 s_apertureUseMask{0};
	std::atomic_int s_numActiveTilingThreads{0};
	SAVED_VALUE(s_tilingApertures);
	SAVED_VALUE(s_apertureUseMask);
	std::mutex s_drawnContentMtx;
	std::unordered_map<MPTR, uint64> s_drawnContent; // apertures with what the host GPU drew, and the hash of that

	static uint64 GX2TilingAperture_HashContent(const TilingAperture& tilingAperture)
	{
		const uint8* data = (const uint8*)memory_getPointerFromVirtualOffset(tilingAperture.addr);
		DualStateHasher hasher;
		uint32 i = 0;
		for (; i + 16 <= tilingAperture.size; i += 16)
			hasher.MixIn(*(const uint64*)(data + i), *(const uint64*)(data + i + 8));
		for (; i < tilingAperture.size; i++)
			hasher.MixInSingle(data[i]);
		return hasher.Finish();
	}

	MPTR GX2TilingAperture_AllocateTilingMemory(uint32 size)
	{
		uint32 currentOffset = 0;
		while( true )
		{
			// align offset
			currentOffset = (currentOffset+0xFFF)&~0xFFF;
			// check if out of range
			if( (currentOffset+size) >= MEMORY_TILINGAPERTURE_AREA_SIZE )
				break;
			// check if range intersects with any already allocated range
			bool isAvailable = true;
			uint32 nextOffset = 0xFFFFFFFF;
			for (uint32 i=0; i<GX2_MAX_ACTIVE_TILING_APERTURES; i++)
			{
				if (!HAS_FLAG(s_apertureUseMask, (1u<<i)))
					continue;
				auto& other = s_tilingApertures[i];
				uint32 startA = currentOffset;
				uint32 endA = startA+size;
				uint32 startB = other.addr - MEMORY_TILINGAPERTURE_AREA_ADDR;
				uint32 endB = startB+other.size;
				if( startA < endB && endA >= startB )
				{
					isAvailable = false;
					nextOffset = std::min(nextOffset, endB);
				}
			}
			if( isAvailable )
				return currentOffset + MEMORY_TILINGAPERTURE_AREA_ADDR;
			currentOffset = nextOffset;
		}
		return MPTR_NULL;
	}

	std::optional<uint32> GX2TilingAperture_GetFreeHandle()
	{
		for (uint32 i=0; i<GX2_MAX_ACTIVE_TILING_APERTURES; i++)
		{
			if (!HAS_FLAG(s_apertureUseMask, (1u<<i)))
				return i;
		}
		return std::nullopt;
	}

	static bool GX2TilingAperture_MayBeDrawn(const TilingAperture& tilingAperture)
	{
		static const bool s_enabled = PerfLog::Tunable("aperture_reads_drawn", 1) != 0; // perf/tuning.txt
		const GX2Surface& surface = tilingAperture.surface;
		return s_enabled && tilingAperture.mipLevel == 0 && HAS_FLAG(surface.resFlag, GX2_RESFLAG_USAGE_COLOR_BUFFER) && !Latte::IsCompressedFormat(surface.format) && surface.format != Latte::E_GX2SURFFMT::D24_S8_UNORM;
	}

	void GX2TilingAperture_RetileTextureAsync(TilingAperture* tilingAperture, bool doWrite)
	{
		GX2Surface& surface = tilingAperture->surface;
		const uint32 mipLevel = tilingAperture->mipLevel;
		LatteAddrLib::AddrSurfaceInfo_OUT surfaceInfo = {0};
		GX2::GX2CalculateSurfaceInfo(&surface, mipLevel, &surfaceInfo);
		const uint32 depth = std::max<uint32>(surfaceInfo.depth, 1), swizzle = surface.swizzle;
		uint32 width = std::max<uint32>((uint32)surface.width >> mipLevel, 1);
		uint32 height = std::max<uint32>((uint32)surface.height >> mipLevel, 1);
		if (Latte::IsCompressedFormat(surface.format))
		{
			width = (width + 3) / 4;
			height = (height + 3) / 4;
		}
		MPTR tiledAddress = surface.imagePtr;
		if (mipLevel > 0)
			tiledAddress = surface.mipPtr + (mipLevel > 1 ? (uint32)surface.mipOffset[mipLevel - 1] : 0);
		uint8* tiled = (uint8*)memory_getPointerFromVirtualOffset(tiledAddress);
		uint8* aperture = (uint8*)memory_getPointerFromVirtualOffset(tilingAperture->addr);

		// What the game drew is in a texture of the host and not in this memory. FIFA 13 draws the light of a stadium, reads it
		// here and packs it: the pitch and the stands were black
		if (doWrite)
		{
			std::unique_lock _l(s_drawnContentMtx);
			const auto drawn = s_drawnContent.extract(tilingAperture->addr);
			_l.unlock();
			if (!drawn.empty() && drawn.mapped() == GX2TilingAperture_HashContent(*tilingAperture))
				return; // only looked at
		}
		else if (GX2TilingAperture_MayBeDrawn(*tilingAperture) && surfaceInfo.bpp != 8 &&
			LatteAsyncCommands_readTexture({surface.imagePtr, (uint32)surfaceInfo.surfSize, surface.format, surfaceInfo.hwTileMode, surface.swizzle, width, height, surfaceInfo.pitch, tilingAperture->sliceIndex, aperture}))
		{
			const uint64 hash = GX2TilingAperture_HashContent(*tilingAperture);
			std::unique_lock _l(s_drawnContentMtx);
			s_drawnContent.insert_or_assign(tilingAperture->addr, hash);
			return;
		}

		const auto copy = [&](uint8* linear) {
			constexpr uint32 LINEAR = 0;
			if (doWrite)
				gx2SurfaceCopySoftware(linear, surfaceInfo.height, surfaceInfo.pitch, 1, 0, 0, LINEAR, tiled, surfaceInfo.height, surfaceInfo.pitch, depth, tilingAperture->sliceIndex, swizzle, (uint32)surfaceInfo.hwTileMode, width, height, surfaceInfo.bpp);
			else
				gx2SurfaceCopySoftware(tiled, surfaceInfo.height, surfaceInfo.pitch, depth, tilingAperture->sliceIndex, swizzle, (uint32)surfaceInfo.hwTileMode, linear, surfaceInfo.height, surfaceInfo.pitch, 1, 0, 0, LINEAR, width, height, surfaceInfo.bpp);
		};
		if (surfaceInfo.bpp != 8)
		{
			copy(aperture);
			return;
		}
		// bytes lie in the aperture in another order
		std::vector<uint8> linear(surfaceInfo.pitch * surfaceInfo.height);
		const auto forEachPixel = [&](auto&& func) {
			for (uint32 y = 0; y < height; y++)
				for (uint32 x = 0; x < width; x++)
					func(linear[y * surfaceInfo.pitch + x], aperture[(y ^ 2) * surfaceInfo.pitch + (x ^ 8)]);
		};
		if (doWrite)
			forEachPixel([](uint8& pixel, uint8& inAperture) { pixel = inAperture; });
		copy(linear.data());
		if (!doWrite)
			forEachPixel([](uint8& pixel, uint8& inAperture) { inAperture = pixel; });
	}

	void GX2TilingAperture_RetileTexture(TilingAperture* tilingAperture, bool doWrite)
	{
		// retiling can be expensive so avoid blocking the CPU emulation thread for bigger textures
		if (tilingAperture->surface.width < 16 && tilingAperture->surface.height < 16 && !GX2TilingAperture_MayBeDrawn(*tilingAperture))
		{
			GX2TilingAperture_RetileTextureAsync(tilingAperture, doWrite);
		}
		else
		{
			// offload to thread and execute other PPC threads in the meantime
			StackAllocator<coreinit::OSEvent> event;
			coreinit::OSInitEvent(&event, coreinit::OSEvent::EVENT_STATE::STATE_NOT_SIGNALED, coreinit::OSEvent::EVENT_MODE::MODE_AUTO);
			++s_numActiveTilingThreads;
			std::future<void> res = std::async(std::launch::async, [](TilingAperture* tilingAperture, bool doWrite, coreinit::OSEvent* event) {
				GX2TilingAperture_RetileTextureAsync(tilingAperture, doWrite);
				coreinit::OSSignalEvent(event);
				--s_numActiveTilingThreads;
			}, tilingAperture, doWrite, &event);
			coreinit::OSWaitEvent(&event);
		}
	}

	void GX2AllocateTilingApertureEx(GX2Surface* surface, uint32 mipLevel, uint32 sliceIndex, uint32 endianMode, uint32be* handleOut, MEMPTR<void>* apertureMemOut)
	{
		ecdLog_log(LogType::GX2, "GX2AllocateTilingApertureEx Tex: {:08x} {}x{} Swizzle: {:08x} tm: {} fmt: {:04x} use: {:02x}", (uint32)surface->imagePtr, (uint32)surface->width, (uint32)surface->height, (uint32)surface->swizzle, (uint32)surface->tileMode.value(), (uint32)surface->format.value(), (uint32)surface->resFlag);

		std::unique_lock _l(s_apertureMtx);
		// get aperture handle
		std::optional<uint32> handle = GX2TilingAperture_GetFreeHandle();
		if (!handle)
		{
			ecdLog_log(LogType::APIErrors, "GX2AllocateTilingApertureEx: Exceeded more than 32 tiling apertures");
			return;
		}
		s_apertureUseMask |= (1u<<*handle);

		uint32 tilingSize = 0;
		// calculate size of texture
		Latte::E_GX2SURFFMT surfaceFormat = surface->format;
		uint32 bitsPerPixel = Latte::GetFormatBits(surfaceFormat);
		if (Latte::IsCompressedFormat(surfaceFormat))
			bitsPerPixel /= (4*4);

		// get surface pitch
		LatteAddrLib::AddrSurfaceInfo_OUT surfaceInfo = {0};
		GX2::GX2CalculateSurfaceInfo(surface, 0, &surfaceInfo);
		uint32 surfacePitch = surfaceInfo.pitch;
		uint32 width = std::max<uint32>((uint32)surface->width >> mipLevel, 1);
		uint32 height = std::max<uint32>((uint32)surface->height >> mipLevel, 1);
		uint32 alignedWidth = (width+3)&~3;
		uint32 alignedHeight = (height+3)&~3;
		tilingSize = (surfacePitch*alignedHeight*bitsPerPixel+7)/8;
		// allocate memory for tiling space
		MPTR tilingAddress = GX2TilingAperture_AllocateTilingMemory(tilingSize);
		if( tilingAddress == MPTR_NULL )
		{
			ecdLog_log(LogType::APIErrors, "GX2AllocateTilingApertureEx: Exceeded available tiling aperture memory");
			s_apertureUseMask &= ~(1u<<*handle);
			return;
		}
		// add tiling aperture entry
		auto& apertureEntry = s_tilingApertures[*handle];
		apertureEntry.addr = tilingAddress;
		apertureEntry.size = tilingSize;
		apertureEntry.endianMode = endianMode;
		apertureEntry.sliceIndex = sliceIndex;
		apertureEntry.mipLevel = mipLevel;
		memcpy(&apertureEntry.surface, surface, sizeof(GX2Surface));
		// return values
		*handleOut = *handle;
		*apertureMemOut = MEMPTR<void>(tilingAddress);
		// load texture data into tiling area
		_l.unlock();
		static const bool s_log = PerfLog::Tunable("log_apertures", 0) != 0; // diagnostics
		if (s_log)
			ecdLog_log(LogType::Force, "Aperture {} opened: {:08x} mips {:08x} {}x{} fmt {:04x} tm {} level {} slice {} swizzle {:x} at {:08x}+{:x} endian {} use {:x}", *handle, (uint32)surface->imagePtr, (uint32)surface->mipPtr, (uint32)surface->width, (uint32)surface->height,
				(uint32)surfaceFormat, (uint32)surface->tileMode.value(), mipLevel, sliceIndex, (uint32)surface->swizzle, tilingAddress, tilingSize, endianMode, (uint32)surface->resFlag);
		GX2TilingAperture_RetileTexture(&apertureEntry, false);
	}

	void GX2FreeTilingAperture(uint32 apertureHandle)
	{
		std::unique_lock _l(s_apertureMtx);
		if (apertureHandle >= GX2_MAX_ACTIVE_TILING_APERTURES || !HAS_FLAG(s_apertureUseMask, (1u<<apertureHandle)))
		{
			ecdLog_log(LogType::APIErrors, "GX2FreeTilingAperture: Invalid handle");
			return;
		}
		TilingAperture& tilingAperture = s_tilingApertures[apertureHandle];
		// heuristic for when writes can be skipped
		bool canSkipWrite = false;
		if (tilingAperture.surface.width > 100 && tilingAperture.surface.format == Latte::E_GX2SURFFMT::D24_S8_UNORM && HAS_FLAG(tilingAperture.surface.resFlag, GX2_RESFLAG_USAGE_COLOR_BUFFER) ) // TP depth buffer (as color) read-only access
			canSkipWrite = true;
		// store texture from tiling area
		_l.unlock();
		if (!canSkipWrite)
			GX2TilingAperture_RetileTexture(&tilingAperture, true);
		_l.lock();
		// remove entry
		tilingAperture = {};
		s_apertureUseMask &= ~(1u<<apertureHandle);
	}

	void GX2ApertureInit()
	{
		cafeExportRegister("gx2", GX2AllocateTilingApertureEx, LogType::GX2);
		cafeExportRegister("gx2", GX2FreeTilingAperture, LogType::GX2);

		s_apertureUseMask = 0;
		for (auto& it : s_tilingApertures)
			it = {};
		s_drawnContent.clear();
	}

	void GX2ApertureShutdown()
	{
		while (s_numActiveTilingThreads != 0)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}

}