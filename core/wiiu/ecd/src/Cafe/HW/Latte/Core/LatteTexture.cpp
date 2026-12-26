#include "bridge/ResolutionScale.h"
#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/Core/LattePerformanceMonitor.h"
#include "Cafe/HW/Latte/Core/LatteTexture.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"

#include "Cafe/HW/Latte/Renderer/Renderer.h"
#include "Cafe/HW/Latte/LatteAddrLib/LatteAddrLib.h"
#include "config/ActiveSettings.h"

// linear_reinterpret=0 (perf/tuning.txt) switches it off: see LatteTexture_IsLinearReinterpretation
static bool LatteTexture_LinearReinterpretEnabled()
{
	static const bool s_enabled = PerfLog::Tunable("linear_reinterpret", 1) != 0;
	return s_enabled;
}

#include "Cafe/GraphicPack/GraphicPack2.h"

#include <boost/container/small_vector.hpp>

struct TexMemOccupancyEntry
{
	uint32 addrStart;
	uint32 addrEnd;
	LatteTextureSliceMipInfo* sliceMipInfo;
};

#define TEX_OCCUPANCY_BUCKET_COUNT		(0x800) // each bucket covers a range of 2MB
#define TEX_OCCUPANCY_BUCKET_SIZE		(0x100000000/TEX_OCCUPANCY_BUCKET_COUNT)

#define loopItrMemOccupancyBuckets(__startAddr, __endAddr)		for(sint32 startBucketIndex = ((__startAddr)/TEX_OCCUPANCY_BUCKET_SIZE), bucketIndex=startBucketIndex; bucketIndex<=((__endAddr-1)/TEX_OCCUPANCY_BUCKET_SIZE); bucketIndex++)

std::vector<TexMemOccupancyEntry> list_texMemOccupancyBucket[TEX_OCCUPANCY_BUCKET_COUNT];

std::atomic_bool s_refreshTextureQueryList;
std::vector<LatteTextureInformation> s_cacheInfoList;

std::vector<LatteTextureInformation> LatteTexture_QueryCacheInfo()
{
	// raise request flag to refresh cache
	s_refreshTextureQueryList.store(true);
	// wait until cleared or until timeout occurred
	auto begin = std::chrono::high_resolution_clock::now();
	while (true)
	{
		if (!s_refreshTextureQueryList)
			break;
		auto dur = std::chrono::high_resolution_clock::now() - begin;
		auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(dur).count();
		if (ms >= 1000) // dont stall more than one second
			return std::vector<LatteTextureInformation>();
	}
	return s_cacheInfoList;
}

void LatteTexture_RefreshInfoCache()
{
	if (!s_refreshTextureQueryList)
		return;
	std::vector<LatteTextureInformation> infoCache;
	std::set<LatteTexture*> visitedTextures;

	std::unordered_set<LatteTextureView*> allViews = LatteTextureViewLookupCache::GetAllViews();
	for (auto& it : allViews)
	{
		LatteTexture* baseTexture = it->baseTexture;
		if(visitedTextures.find(baseTexture) != visitedTextures.end())
			continue;
		visitedTextures.emplace(baseTexture);
		// add cache info
		auto& entry = infoCache.emplace_back();
		entry.physAddress = baseTexture->physAddress;
		entry.physMipAddress = baseTexture->physMipAddress;
		entry.width = baseTexture->width;
		entry.height = baseTexture->height;
		entry.depth = baseTexture->depth;
		entry.pitch = baseTexture->pitch;
		entry.mipLevels = baseTexture->mipLevels;
		entry.format = baseTexture->format;
		entry.isDepth = baseTexture->isDepth;
		entry.dim = baseTexture->dim;
		entry.tileMode = baseTexture->tileMode;
		entry.lastAccessTick = baseTexture->lastAccessTick;
		entry.lastAccessFrameCount = baseTexture->lastAccessFrameCount;
		entry.isUpdatedOnGPU = baseTexture->isUpdatedOnGPU;
		// overwrite info
		entry.overwriteInfo.hasResolutionOverwrite = baseTexture->overwriteInfo.hasResolutionOverwrite;
		entry.overwriteInfo.width = baseTexture->overwriteInfo.width;
		entry.overwriteInfo.height = baseTexture->overwriteInfo.height;
		entry.overwriteInfo.depth = baseTexture->overwriteInfo.depth;
		// count number of alternative views
		entry.alternativeViewCount = 0;
		// views
		for (auto& viewItr : baseTexture->views)
		{
			if(viewItr == baseTexture->baseView)
				continue;
			auto& viewEntry = entry.views.emplace_back();
			viewEntry.physAddress = viewItr->baseTexture->physAddress;
			viewEntry.physMipAddress = viewItr->baseTexture->physMipAddress;
			viewEntry.width = viewItr->baseTexture->width;
			viewEntry.height = viewItr->baseTexture->height;
			viewEntry.pitch = viewItr->baseTexture->pitch;
			viewEntry.firstMip = viewItr->firstMip;
			viewEntry.numMip = viewItr->numMip;
			viewEntry.firstSlice = viewItr->firstSlice;
			viewEntry.numSlice = viewItr->numSlice;
			viewEntry.format = viewItr->format;
			viewEntry.dim = viewItr->dim;
		}
	}
	std::swap(s_cacheInfoList, infoCache);
	s_refreshTextureQueryList.store(false);
}

void LatteTexture_AddTexMemOccupancyInterval(LatteTextureSliceMipInfo* sliceMipInfo)
{
	TexMemOccupancyEntry entry;
	entry.addrStart = sliceMipInfo->addrStart;
	entry.addrEnd = sliceMipInfo->addrEnd;
	entry.sliceMipInfo = sliceMipInfo;
	loopItrMemOccupancyBuckets(entry.addrStart, entry.addrEnd)
		list_texMemOccupancyBucket[bucketIndex].push_back(entry);
}

void LatteTexture_RegisterTextureMemoryOccupancy(LatteTexture* texture)
{
	sint32 mipLevels = texture->mipLevels;
	sint32 sliceCount = texture->depth;
	for (sint32 mipIndex = 0; mipIndex < mipLevels; mipIndex++)
	{
		sint32 mipSliceCount;
		if (texture->Is3DTexture())
			mipSliceCount = std::max(1, sliceCount >> mipIndex);
		else
			mipSliceCount = sliceCount;
		for (sint32 sliceIndex = 0; sliceIndex < mipSliceCount; sliceIndex++)
		{
			LatteTextureSliceMipInfo* sliceMipInfo = texture->sliceMipInfo + texture->GetSliceMipArrayIndex(sliceIndex, mipIndex);
			LatteTexture_AddTexMemOccupancyInterval(sliceMipInfo);
		}
	}
}

void LatteTexture_RemoveTexMemOccupancyInterval(LatteTexture* texture, LatteTextureSliceMipInfo* sliceMipInfo)
{
	loopItrMemOccupancyBuckets(sliceMipInfo->addrStart, sliceMipInfo->addrEnd)
	{
		for (sint32 i = 0; i < list_texMemOccupancyBucket[bucketIndex].size(); i++)
		{
			if (list_texMemOccupancyBucket[bucketIndex][i].sliceMipInfo->texture == texture)
			{
				list_texMemOccupancyBucket[bucketIndex].erase(list_texMemOccupancyBucket[bucketIndex].begin() + i);
				i--;
				continue;
			}
		}
	}
}

void LatteTexture_UnregisterTextureMemoryOccupancy(LatteTexture* texture)
{
	sint32 mipLevels = texture->mipLevels;
	sint32 sliceCount = texture->depth;
	for (sint32 mipIndex = 0; mipIndex < mipLevels; mipIndex++)
	{
		sint32 mipSliceCount;
		if (texture->Is3DTexture())
			mipSliceCount = std::max(1, sliceCount >> mipIndex);
		else
			mipSliceCount = sliceCount;
		for (sint32 sliceIndex = 0; sliceIndex < mipSliceCount; sliceIndex++)
		{
			LatteTextureSliceMipInfo* sliceMipInfo = texture->sliceMipInfo + texture->GetSliceMipArrayIndex(sliceIndex, mipIndex);
			LatteTexture_RemoveTexMemOccupancyInterval(texture, sliceMipInfo);
		}
	}
}

void LatteTexture_Invalidate(uint32 physAddr, uint32 size)
{
	if (size == 0xFFFFFFFF)
		return; // full cache invalidation for all textures is too expensive, so for now lets ignore it. Most likely games don't use this anyway when they are modifying a single texture
	std::vector<LatteTexture*> textures;
	LatteTC_LookupTexturesByPhysAddr(physAddr, textures);
	uint32 invalidationVal = LatteGPUState.frameCounter - 1;
	for (LatteTexture* texture : textures)
		texture->lastDataUpdateFrameCounter = invalidationVal;
}

template<typename TFunc>
static void LatteTexture_ForEachSliceIn(MPTR address, uint32 size, TFunc func)
{
	const uint32 end = address + size;
	loopItrMemOccupancyBuckets(address, end)
		for (auto& occupancy : list_texMemOccupancyBucket[bucketIndex])
			if (occupancy.sliceMipInfo->estDataAddrStart < end && occupancy.sliceMipInfo->estDataAddrEnd > address)
				func(*occupancy.sliceMipInfo);
}

// New data was put into the game's memory there, by a copy that the graphics thread made without the host GPU. Pictures of
// what had been there before must neither be shown nor be copied into other textures of the same memory
void LatteTexture_MemoryWritten(MPTR address, uint32 size)
{
	LatteTexture_ForEachSliceIn(address, size, [&](LatteTextureSliceMipInfo& slice) {
		LatteTexture* texture = slice.texture;
		if (texture->isUpdatedOnGPU && !texture->IsCompressedFormat())
		{
			// perhaps a render target that is still in use. Watch Dogs puts the same old data into two of them in every frame
			const bool isCovered = slice.estDataAddrStart >= address && slice.estDataAddrEnd <= address + size;
			if (!isCovered || LatteTexture_CalculateTextureDataHash(texture) == texture->texDataHash2)
				return;
		}
		static sint64 s_logLeft = PerfLog::Tunable("log_memory_writes", 0); // diagnostics
		if (s_logLeft > 0 && texture->isUpdatedOnGPU && s_logLeft--)
			ecdLog_log(LogType::Force, "Memory {:08x}+{:x} written over {:08x} {}x{} fmt {:04x} slice {} mip {}", address, size, texture->physAddress, texture->width, texture->height, (uint32)texture->format, slice.sliceIndex, slice.mipIndex);
		slice.lastDynamicUpdate = 0;
		texture->isMemoryWritten = true;
	});
}

// Did the host GPU write there last, so that the game's memory does not have the data?
bool LatteTexture_IsNewestOnGPU(MPTR address, uint32 size)
{
	bool isNewestOnGPU = false;
	LatteTexture_ForEachSliceIn(address, size, [&](LatteTextureSliceMipInfo& slice) {
		isNewestOnGPU |= slice.texture->isUpdatedOnGPU && slice.lastDynamicUpdate != 0;
	});
	return isNewestOnGPU;
}

// Is there a texture that the host GPU draws into? These are drawn and copied about in every frame
bool LatteTexture_IsRenderTargetMemory(MPTR address, uint32 size)
{
	bool isRenderTarget = false;
	LatteTexture_ForEachSliceIn(address, size, [&](LatteTextureSliceMipInfo& slice) {
		isRenderTarget |= slice.texture->isUpdatedOnGPU;
	});
	return isRenderTarget;
}

// calculate the actually accessed data range
// the resulting range is an estimate and may be smaller than the actual slice size (but not larger)
void LatteTexture_EstimateMipSliceAccessedDataRange(LatteTexture* texture, sint32 sliceIndex, sint32 mipIndex, LatteTextureSliceMipInfo* sliceMipInfo)
{
	uint32 estAddrStart;
	uint32 estAddrEnd;
	LatteTextureLoader_estimateAccessedDataRange(texture, sliceIndex, mipIndex, estAddrStart, estAddrEnd);

	ecd_assert_debug(estAddrStart >= sliceMipInfo->addrStart);
	ecd_assert_debug(estAddrEnd <= sliceMipInfo->addrEnd);
	ecd_assert_debug(estAddrStart <= estAddrEnd);

	sliceMipInfo->estDataAddrStart = estAddrStart;
	sliceMipInfo->estDataAddrEnd = estAddrEnd;
}

void LatteTexture_InitSliceAndMipInfo(LatteTexture* texture)
{
	ecd_assert_debug(texture->mipLevels > 0);
	ecd_assert_debug(texture->depth > 0);
	sint32 mipSliceCount = texture->GetSliceMipArraySize();
	texture->sliceMipInfo = new LatteTextureSliceMipInfo[mipSliceCount]();
	// todo - mipLevels can be greater than maximum possible mip count. How to handle this? Probably should differentiate between mipLevels and effective mip levels
	sint32 mipLevels = texture->mipLevels;
	sint32 sliceCount = texture->depth;

	for (sint32 mipIndex = 0; mipIndex < mipLevels; mipIndex++)
	{
		sint32 mipSliceCount;
		if (texture->Is3DTexture())
		{
			mipSliceCount = std::max(1, sliceCount >> mipIndex);
		}
		else
			mipSliceCount = sliceCount;
		for (sint32 sliceIndex = 0; sliceIndex < mipSliceCount; sliceIndex++)
		{
			uint32 calcSliceAddr;
			uint32 calcSliceSize;
			sint32 calcSubSliceIndex;
			LatteAddrLib::CalculateMipAndSliceAddr(texture->physAddress, texture->physMipAddress, texture->format, texture->width, texture->height, texture->depth, texture->dim, texture->tileMode, texture->swizzle, 0, mipIndex, sliceIndex, &calcSliceAddr, &calcSliceSize, &calcSubSliceIndex);
			LatteTextureSliceMipInfo* sliceMipInfo = texture->sliceMipInfo + texture->GetSliceMipArrayIndex(sliceIndex, mipIndex);
			sliceMipInfo->addrStart = calcSliceAddr;
			sliceMipInfo->addrEnd = calcSliceAddr + calcSliceSize;
			sliceMipInfo->subIndex = calcSubSliceIndex;
			sliceMipInfo->dataChecksum = 0;
			sliceMipInfo->sliceIndex = sliceIndex;
			sliceMipInfo->mipIndex = mipIndex;
			sliceMipInfo->texture = texture;
			// get additional slice/mip info
			LatteAddrLib::AddrSurfaceInfo_OUT surfaceInfo;
			LatteAddrLib::GX2CalculateSurfaceInfo(texture->format, texture->width, texture->height, texture->depth, texture->dim, Latte::MakeGX2TileMode(texture->tileMode), 0, mipIndex, &surfaceInfo);
			sliceMipInfo->tileMode = surfaceInfo.hwTileMode;

			if (mipIndex == 0)
				sliceMipInfo->pitch = texture->pitch; // for the base level, use the pitch value configured in hardware
			else
				sliceMipInfo->pitch = surfaceInfo.pitch;
			LatteTexture_EstimateMipSliceAccessedDataRange(texture, sliceIndex, mipIndex, sliceMipInfo);
		}
	}
}

// if this function returns false, textures will not be synchronized even if their data overlaps
bool LatteTexture_IsFormatViewCompatible(Latte::E_GX2SURFFMT formatA, Latte::E_GX2SURFFMT formatB)
{
	if(formatA == formatB)
		return true; // if the format is identical then compatibility must be guaranteed (otherwise we can't create the necessary default view of a texture)

	// todo - find a better way to handle this
	for (sint32 swap = 0; swap < 2; swap++)
	{
		// other formats
		// seems like format 0x19 (RGB10_A2) has issues on OpenGL Intel and AMD when copying texture data
		Latte::E_HWFMT hwFormatA = Latte::GetHWFormat(formatA);
		Latte::E_HWFMT hwFormatB = Latte::GetHWFormat(formatB);
		if (hwFormatA == Latte::E_HWFMT::HWFMT_2_10_10_10 && formatB == Latte::E_GX2SURFFMT::R11_G11_B10_FLOAT)
			return false;
		if (formatA == Latte::E_GX2SURFFMT::R11_G11_B10_FLOAT && hwFormatB == Latte::E_HWFMT::HWFMT_2_10_10_10)
			return false;

		if (hwFormatA == Latte::E_HWFMT::HWFMT_2_10_10_10 && formatB == Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM)
			return false;
		if (formatA == Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM && hwFormatB == Latte::E_HWFMT::HWFMT_2_10_10_10)
			return false;

		// format A1B5G5R5 views are not compatible with other 16-bit formats in OpenGL
		if (formatA == Latte::E_GX2SURFFMT::A1_B5_G5_R5_UNORM || formatB == Latte::E_GX2SURFFMT::A1_B5_G5_R5_UNORM)
			return false;
		// used in N64 VC (E.g. Super Mario 64)

		// used in Smash
		if (formatA == Latte::E_GX2SURFFMT::D24_S8_UNORM && formatB == Latte::E_GX2SURFFMT::R10_G10_B10_A2_SNORM)
			return false;
		if (formatA == Latte::E_GX2SURFFMT::R32_FLOAT && formatB == Latte::E_GX2SURFFMT::R10_G10_B10_A2_SNORM)
			return false;

		// loop again with swapped vars
		Latte::E_GX2SURFFMT temp = formatA;
		formatA = formatB;
		formatB = temp;
	}
	return true;
}

// The same pixels with and without the sRGB curve. Games draw a picture as one and sample it as the other. The renderer has
// one image with two views for them (texture_isViewFormatCompatible), so nothing is copied in between
bool LatteTexture_IsSrgbPair(Latte::E_GX2SURFFMT formatA, Latte::E_GX2SURFFMT formatB)
{
	static const sint64 s_views = PerfLog::Tunable("srgb_views", 1);
	return PerfLog::Rule(s_views) &&
		((formatA == Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM && formatB == Latte::E_GX2SURFFMT::R8_G8_B8_A8_SRGB) ||
		(formatA == Latte::E_GX2SURFFMT::R8_G8_B8_A8_SRGB && formatB == Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM));
}

bool LatteTexture_IsTexelSizeCompatibleFormat(Latte::E_GX2SURFFMT formatA, Latte::E_GX2SURFFMT formatB)
{
	// handle some special cases where formats are incompatible regardless of equal bpp
	if (formatA == Latte::E_GX2SURFFMT::D24_S8_UNORM && formatB == Latte::E_GX2SURFFMT::D32_FLOAT)
		return false;
	if (Latte::IsCompressedFormat(formatA) && Latte::IsCompressedFormat(formatB))
	{
		if (Latte::GetHWFormat(formatA) != Latte::GetHWFormat(formatB))
			return false; // compressed formats with different encodings are considered incompatible
	}
	return Latte::GetFormatBits((Latte::E_GX2SURFFMT)formatA) == Latte::GetFormatBits((Latte::E_GX2SURFFMT)formatB);
}

void LatteTexture_copyData(LatteTexture* srcTexture, LatteTexture* dstTexture, sint32 mipCount, sint32 sliceCount)
{
	ecd_assert_debug(mipCount != 0);
	ecd_assert_debug(sliceCount != 0);
	bool rescaled = false;
	sint32 effectiveCopyWidth = srcTexture->width;
	sint32 effectiveCopyHeight = srcTexture->height;
	if (LatteTexture_doesEffectiveRescaleRatioMatch(dstTexture, 0, srcTexture, 0))
	{
		// adjust copy size
		LatteTexture_scaleToEffectiveSize(dstTexture, &effectiveCopyWidth, &effectiveCopyHeight, 0);
	}
	else
	{
		sint32 effectiveWidth_dst, effectiveHeight_dst;
		srcTexture->GetEffectiveSize(effectiveWidth_dst, effectiveHeight_dst, 0);
		sint32 effectiveWidth_src, effectiveHeight_src;
		dstTexture->GetEffectiveSize(effectiveWidth_src, effectiveHeight_src, 0);

		debug_printf("texture_copyData(): Effective size mismatch\n");
		ecdLog_logDebug(LogType::Force, "texture_copyData(): Effective size mismatch (due to texture rule)");
		ecdLog_logDebug(LogType::Force, "Destination: origResolution {:04}x{:04} effectiveResolution {:04}x{:04} fmt {:04x} mipIndex {}", srcTexture->width, srcTexture->height, effectiveWidth_dst, effectiveHeight_dst, (uint32)dstTexture->format, 0);
		ecdLog_logDebug(LogType::Force, "Source:      origResolution {:04}x{:04} effectiveResolution {:04}x{:04} fmt {:04x} mipIndex {}", srcTexture->width, srcTexture->height, effectiveWidth_src, effectiveHeight_src, (uint32)srcTexture->format, 0);
		rescaled = true;
	}
	for (sint32 mipIndex = 0; mipIndex < mipCount; mipIndex++)
	{
		sint32 sliceCopyWidth = std::max(effectiveCopyWidth >> mipIndex, 1);
		sint32 sliceCopyHeight = std::max(effectiveCopyHeight >> mipIndex, 1);
		if (rescaled)
			EmuCoreD_CopyRescaled(srcTexture, mipIndex, 0, 0, 0, dstTexture, mipIndex, 0, 0, 0, srcTexture->GetMipWidth(mipIndex), srcTexture->GetMipHeight(mipIndex), sliceCount);
		else
			g_renderer->texture_copyImageSubData(srcTexture, mipIndex, 0, 0, 0, dstTexture, mipIndex, 0, 0, 0, sliceCopyWidth, sliceCopyHeight, sliceCount);
		sint32 mipSliceCount = sliceCount;
		if (dstTexture->Is3DTexture())
			mipSliceCount >>= mipIndex;
		for (sint32 sliceIndex = 0; sliceIndex < mipSliceCount; sliceIndex++)
		{
			LatteTextureSliceMipInfo* srcTexSliceInfo = srcTexture->sliceMipInfo + srcTexture->GetSliceMipArrayIndex(sliceIndex, mipIndex);
			LatteTextureSliceMipInfo* dstTexSliceInfo = dstTexture->sliceMipInfo + dstTexture->GetSliceMipArrayIndex(sliceIndex, mipIndex);
			dstTexSliceInfo->lastDynamicUpdate = srcTexSliceInfo->lastDynamicUpdate;
		}
	}
}

template<bool bothMustMatch>
bool LatteTexture_DoesWidthHeightMatch(Latte::E_GX2SURFFMT format1, uint32 width1, uint32 height1, Latte::E_GX2SURFFMT format2, uint32 width2, uint32 height2)
{
	if (Latte::IsCompressedFormat(format1))
	{
		width1 <<= 2;
		height1 <<= 2;
	}
	if (Latte::IsCompressedFormat(format2))
	{
		width2 <<= 2;
		height2 <<= 2;
	}
	if constexpr(bothMustMatch)
		return width1 == width2 && height1 == height2;
	else
		return width1 == width2 || height1 == height2;
}

bool FrameMap_Enabled(); void FrameMap_Note(const std::string& text); // VulkanRendererCore.cpp, perf/tuning.txt frame_map

void LatteTexture_CopySlice(LatteTexture* srcTexture, sint32 srcSlice, sint32 srcMip, LatteTexture* dstTexture, sint32 dstSlice, sint32 dstMip, sint32 srcX, sint32 srcY, sint32 dstX, sint32 dstY, sint32 width, sint32 height, sint32 sliceCount = 1)
{
	if (FrameMap_Enabled())
		FrameMap_Note(fmt::format("SYNC {:08x} {}x{} fmt {:04x} d{} m{} s{}+{} -> {:08x} {}x{} fmt {:04x} d{} mips {} m{} s{}+{} size {}x{}",
		srcTexture->physAddress, srcTexture->width, srcTexture->height, (uint32)srcTexture->format, srcTexture->isDepth, srcMip, srcSlice, sliceCount,
		dstTexture->physAddress, dstTexture->width, dstTexture->height, (uint32)dstTexture->format, dstTexture->isDepth, dstTexture->mipLevels, dstMip, dstSlice, sliceCount, width, height));
	if (srcTexture->isDepth != dstTexture->isDepth)
	{
		for (sint32 s = 0; s < sliceCount; s++)
			g_renderer->surfaceCopy_copySurfaceWithFormatConversion(srcTexture, srcMip, srcSlice + s, dstTexture, dstMip, dstSlice + s, width, height);
		return;
	}
	// rescale copy size
	sint32 effectiveCopyWidth = width;
	sint32 effectiveCopyHeight = height;
	LatteTexture_scaleToEffectiveSize(srcTexture, &effectiveCopyWidth, &effectiveCopyHeight, 0);

	sint32 effectiveSrcX = srcX;
	sint32 effectiveSrcY = srcY;
	LatteTexture_scaleToEffectiveSize(srcTexture, &effectiveSrcX, &effectiveSrcY, 0);

	sint32 effectiveDstX = dstX;
	sint32 effectiveDstY = dstY;
	LatteTexture_scaleToEffectiveSize(dstTexture, &effectiveDstX, &effectiveDstY, 0);

	// check if rescale is compatible
	if (LatteTexture_doesEffectiveRescaleRatioMatch(dstTexture, 0, srcTexture, 0) == false)
	{
		sint32 effectiveWidth_src = srcTexture->overwriteInfo.hasResolutionOverwrite ? srcTexture->overwriteInfo.width : srcTexture->width;
		sint32 effectiveHeight_src = srcTexture->overwriteInfo.hasResolutionOverwrite ? srcTexture->overwriteInfo.height : srcTexture->height;
		sint32 effectiveWidth_dst = dstTexture->overwriteInfo.hasResolutionOverwrite ? dstTexture->overwriteInfo.width : dstTexture->width;
		sint32 effectiveHeight_dst = dstTexture->overwriteInfo.hasResolutionOverwrite ? dstTexture->overwriteInfo.height : dstTexture->height;
		if (ecdLog_isLoggingEnabled(LogType::TextureCache))
		{
			ecdLog_log(LogType::Force, "_copySlice(): Unable to sync textures with mismatching scale ratio (due to texture rule)");
			float ratioWidth_src = (float)effectiveWidth_src / (float)srcTexture->width;
			float ratioHeight_src = (float)effectiveHeight_src / (float)srcTexture->height;
			float ratioWidth_dst = (float)effectiveWidth_dst / (float)dstTexture->width;
			float ratioHeight_dst = (float)effectiveHeight_dst / (float)dstTexture->height;
			ecdLog_log(LogType::Force, "Source:      {:08x} origResolution {:4}/{:4} effectiveResolution {:4}/{:4} fmt {:04x} mipIndex {} ratioW/H: {:.4}/{:.4}", srcTexture->physAddress, srcTexture->width, srcTexture->height, effectiveWidth_src, effectiveHeight_src, (uint32)srcTexture->format, srcMip, ratioWidth_src, ratioHeight_src);
			ecdLog_log(LogType::Force, "Destination: {:08x} origResolution {:4}/{:4} effectiveResolution {:4}/{:4} fmt {:04x} mipIndex {} ratioW/H: {:.4}/{:.4}", dstTexture->physAddress, dstTexture->width, dstTexture->height, effectiveWidth_dst, effectiveHeight_dst, (uint32)dstTexture->format, dstMip, ratioWidth_dst, ratioHeight_dst);
		}
		EmuCoreD_CopyRescaled(srcTexture, srcMip, srcX, srcY, srcSlice, dstTexture, dstMip, dstX, dstY, dstSlice, width, height, sliceCount);
		return;
	}
	// todo - store 'lastUpdated' value per slice/mip and copy it's value when copying the slice data
	g_renderer->texture_copyImageSubData(srcTexture, srcMip, effectiveSrcX, effectiveSrcY, srcSlice, dstTexture, dstMip, effectiveDstX, effectiveDstY, dstSlice, effectiveCopyWidth, effectiveCopyHeight, sliceCount);
}

bool LatteTexture_GetSubtextureSliceAndMip(LatteTexture* baseTexture, LatteTexture* mipTexture, sint32* baseSliceIndex, sint32* baseMipIndex)
{
	LatteTextureSliceMipInfo* mipTextureSliceInfo = mipTexture->sliceMipInfo + mipTexture->GetSliceMipArrayIndex(0, 0);
	// todo - this can be optimized by first determining the mip level from pitch
	for (sint32 mipIndex = 0; mipIndex < baseTexture->mipLevels; mipIndex++)
	{
		sint32 sliceCount;
		if (baseTexture->Is3DTexture())
			sliceCount = std::max(baseTexture->depth >> mipIndex, 1);
		else
			sliceCount = baseTexture->depth;
		for (sint32 sliceIndex = 0; sliceIndex < sliceCount; sliceIndex++)
		{
			LatteTextureSliceMipInfo* sliceMipInfo = baseTexture->sliceMipInfo + baseTexture->GetSliceMipArrayIndex(sliceIndex, mipIndex);
			if (sliceMipInfo->addrStart == mipTextureSliceInfo->addrStart && sliceMipInfo->subIndex == mipTextureSliceInfo->subIndex)
			{
				*baseSliceIndex = sliceIndex;
				*baseMipIndex = mipIndex;
				return true;
			}
			// todo - support overlapping textures with a non-zero y-offset
		}
	}
	return false;
}

// if a texture shares memory with another texture then flag those textures as invalidated (on next use, synchronize data)
void LatteTexture_MarkDynamicTextureAsChanged(LatteTextureView* textureView, sint32 sliceIndex, sint32 mipIndex, uint64 eventCounter)
{
	LatteTexture* baseTexture = textureView->baseTexture;
	baseTexture->lastWriteEventCounter = eventCounter;
	baseTexture->missedClear = {}; // older than what is written now

	sint32 aSliceIndex = textureView->firstSlice + sliceIndex;
	sint32 aMipIndex = textureView->firstMip + mipIndex;
	LatteTextureSliceMipInfo* baseSliceMipInfo = baseTexture->sliceMipInfo + baseTexture->GetSliceMipArrayIndex(aSliceIndex, aMipIndex);
	baseSliceMipInfo->lastDynamicUpdate = eventCounter;

	LatteTexture_MarkConnectedTexturesForReloadFromDynamicTextures(textureView->baseTexture);
}

void LatteTexture_SyncSlice(LatteTexture* srcTexture, sint32 srcSliceIndex, sint32 srcMipIndex, LatteTexture* dstTexture, sint32 dstSliceIndex, sint32 dstMipIndex, sint32 sliceCount = 1)
{
	sint32 srcWidth = srcTexture->width;
	sint32 srcHeight = srcTexture->height;
	sint32 dstWidth = dstTexture->width;
	sint32 dstHeight = dstTexture->height;

	if(srcTexture->overwriteInfo.hasFormatOverwrite != dstTexture->overwriteInfo.hasFormatOverwrite)
		return; // dont sync: format overwrite state needs to match. Not strictly necessary but it simplifies logic down the road
	else if(srcTexture->overwriteInfo.hasFormatOverwrite && srcTexture->overwriteInfo.format != dstTexture->overwriteInfo.format)
		return; // both are overwritten but with different formats

	if (LatteTexture_LinearReinterpretEnabled() && srcTexture->GetBPP() != dstTexture->GetBPP() && !srcTexture->IsCompressedFormat() && !dstTexture->IsCompressedFormat() && !srcTexture->isDepth && !dstTexture->isDepth)
	{
		// linear reinterpretation (see LatteTexture_IsLinearReinterpretation): copy the bytes of each row
		const sint32 srcRowBytes = std::max(srcWidth >> srcMipIndex, 1) * (sint32)srcTexture->GetBPP() / 8;
		const sint32 dstRowBytes = std::max(dstWidth >> dstMipIndex, 1) * (sint32)dstTexture->GetBPP() / 8;
		const sint32 rows = std::min(std::max(srcHeight >> srcMipIndex, 1), std::max(dstHeight >> dstMipIndex, 1));
		for (sint32 s = 0; s < sliceCount; s++)
			g_renderer->texture_copyImageBytes(srcTexture, srcMipIndex, srcSliceIndex + s, dstTexture, dstMipIndex, dstSliceIndex + s, std::min(srcRowBytes, dstRowBytes), rows);
		return;
	}

	if (srcMipIndex == 0 && dstMipIndex == 0 && (srcTexture->tileMode == Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED || srcTexture->tileMode == Latte::E_HWTILEMODE::TM_1D_TILED_THIN1) && srcTexture->height > dstTexture->height && (srcTexture->height % dstTexture->height) == 0)
	{
		bool isMatch = srcTexture->tileMode == Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED;
		if (srcTexture->tileMode == Latte::E_HWTILEMODE::TM_1D_TILED_THIN1 && srcTexture->width == 32)
		{
			// special case for CoD BO2, where 1024x32 and 32x32x32 textures share memory
			isMatch = true;
		}

		if (isMatch && srcTexture->IsCompressedFormat() == false && dstTexture->IsCompressedFormat() == false)
		{
			sint32 virtualSlices = srcTexture->height / dstTexture->height;
			if (dstTexture->depth == virtualSlices)
			{
				// special case for Ninja Gaiden
				// it initializes a 24x24x24 texture array as a 24x576x1 2D texture (using tilemode 1)
				sint32 copyWidth = std::min(srcWidth, dstWidth);
				sint32 copyHeight = std::min(srcHeight, dstHeight);
				for (sint32 slice = 0; slice < virtualSlices; slice++)
					LatteTexture_CopySlice(srcTexture, srcSliceIndex, srcMipIndex, dstTexture, dstSliceIndex + slice, dstMipIndex, 0, slice * dstTexture->height, 0, 0, copyWidth, copyHeight);
			}
			return;
		}
	}

	bool srcIsCompressed = srcTexture->IsCompressedFormat();
	bool dstIsCompressed = dstTexture->IsCompressedFormat();

	if (srcIsCompressed != dstIsCompressed)
	{
		// convert into unit of source texture
		if (srcIsCompressed == false)
		{
			// destination compressed, source uncompressed (integer format)
			dstWidth >>= 2;
			dstHeight >>= 2;
		}
		else
		{
			// destination uncompressed (integer format), source compressed
			dstWidth <<= 2;
			dstHeight <<= 2;
		}
	}

	srcWidth = std::max(srcWidth >> srcMipIndex, 1);
	srcHeight = std::max(srcHeight >> srcMipIndex, 1);
	dstWidth = std::max(dstWidth >> dstMipIndex, 1);
	dstHeight = std::max(dstHeight >> dstMipIndex, 1);

	sint32 copyWidth = std::min(srcWidth, dstWidth);
	sint32 copyHeight = std::min(srcHeight, dstHeight);

	LatteTexture_CopySlice(srcTexture, srcSliceIndex, srcMipIndex, dstTexture, dstSliceIndex, dstMipIndex, 0, 0, 0, 0, copyWidth, copyHeight, sliceCount);
}

static bool _LatteTexture_SyncCoversFullDst(LatteTexture* src, sint32 srcMip, LatteTexture* dst, sint32 dstMip)
{
	if (src->overwriteInfo.hasFormatOverwrite != dst->overwriteInfo.hasFormatOverwrite)
		return false;
	if (src->overwriteInfo.hasFormatOverwrite && src->overwriteInfo.format != dst->overwriteInfo.format)
		return false;
	if (src->IsCompressedFormat() != dst->IsCompressedFormat())
		return false;
	if (LatteTexture_LinearReinterpretEnabled() && src->GetBPP() != dst->GetBPP())
		return false;
	if (src->isDepth == dst->isDepth && !LatteTexture_doesEffectiveRescaleRatioMatch(dst, 0, src, 0))
		return false;
	if (srcMip == 0 && dstMip == 0 &&
		(src->tileMode == Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED || src->tileMode == Latte::E_HWTILEMODE::TM_1D_TILED_THIN1) &&
		src->height > dst->height && (src->height % dst->height) == 0 &&
		!src->IsCompressedFormat() && !dst->IsCompressedFormat())
		return false;
	return std::max(src->width >> srcMip, 1) >= std::max(dst->width >> dstMip, 1) &&
		std::max(src->height >> srcMip, 1) >= std::max(dst->height >> dstMip, 1);
}

static bool _LatteTexture_IsSyncSuperseded(LatteTexture* dst, sint32 dstSlice, sint32 dstMip, uint64 candidateTs)
{
	for (auto& otherRel : dst->list_compatibleRelations)
	{
		LatteTexture* otherSrc = nullptr;
		sint32 otherSrcSlice = 0;
		sint32 otherSrcMip = 0;
		if (dst == otherRel->baseTexture)
		{
			if (dstMip < otherRel->baseMipIndex || dstMip >= otherRel->baseMipIndex + otherRel->mipCount)
				continue;
			const sint32 cMip = dstMip - otherRel->baseMipIndex;
			const sint32 otherSlices = otherRel->baseTexture->Is3DTexture() ? (otherRel->sliceCount >> cMip) : otherRel->sliceCount;
			if (dstSlice < otherRel->baseSliceIndex || dstSlice >= otherRel->baseSliceIndex + otherSlices)
				continue;
			otherSrc = otherRel->subTexture;
			otherSrcSlice = dstSlice - otherRel->baseSliceIndex;
			otherSrcMip = cMip;
		}
		else
		{
			if (dstMip < 0 || dstMip >= otherRel->mipCount)
				continue;
			const sint32 otherSlices = otherRel->baseTexture->Is3DTexture() ? (otherRel->sliceCount >> dstMip) : otherRel->sliceCount;
			if (dstSlice < 0 || dstSlice >= otherSlices)
				continue;
			otherSrc = otherRel->baseTexture;
			otherSrcSlice = otherRel->baseSliceIndex + dstSlice;
			otherSrcMip = otherRel->baseMipIndex + dstMip;
		}
		const uint64 otherTs = otherSrc->sliceMipInfo[otherSrc->GetSliceMipArrayIndex(otherSrcSlice, otherSrcMip)].lastDynamicUpdate;
		if (otherTs > candidateTs && _LatteTexture_SyncCoversFullDst(otherSrc, otherSrcMip, dst, dstMip))
			return true;
	}
	return false;
}

void LatteTexture_UpdateTextureFromDynamicChanges(LatteTexture* texture)
{
	static const bool s_skipSuperseded = PerfLog::Tunable("tex_sync_skip_superseded", 1) != 0;
	static const bool s_batchSlices = PerfLog::Tunable("tex_sync_batch_slices", 1) != 0;
	const bool checkSuperseded = s_skipSuperseded && texture->list_compatibleRelations.size() > 1;

	for (auto& texRel : texture->list_compatibleRelations)
	{
		LatteTexture* baseTexture = texRel->baseTexture;
		LatteTexture* subTexture = texRel->subTexture;
		const bool dstIsBase = (texture == baseTexture);
		LatteTexture* srcTexture = dstIsBase ? subTexture : baseTexture;
		const bool canBatchSlices = s_batchSlices && srcTexture->isDepth == texture->isDepth &&
			!srcTexture->Is3DTexture() && !texture->Is3DTexture();

		for (sint32 cMipIndex = 0; cMipIndex < texRel->mipCount; cMipIndex++)
		{
			sint32 mipSliceCount = texRel->sliceCount;
			if (texRel->baseTexture->Is3DTexture())
			{
				ecd_assert_debug(cMipIndex == 0); // values above 0 need testing
				mipSliceCount >>= cMipIndex;
			}
			const sint32 srcMip = dstIsBase ? cMipIndex : (texRel->baseMipIndex + cMipIndex);
			const sint32 dstMip = dstIsBase ? (texRel->baseMipIndex + cMipIndex) : cMipIndex;

			auto needsSync = [&](sint32 cSlice) -> bool
			{
				const sint32 srcSlice = dstIsBase ? cSlice : (texRel->baseSliceIndex + cSlice);
				const sint32 dstSlice = dstIsBase ? (texRel->baseSliceIndex + cSlice) : cSlice;
				LatteTextureSliceMipInfo* srcInfo = srcTexture->sliceMipInfo + srcTexture->GetSliceMipArrayIndex(srcSlice, srcMip);
				LatteTextureSliceMipInfo* dstInfo = texture->sliceMipInfo + texture->GetSliceMipArrayIndex(dstSlice, dstMip);
				if (dstInfo->lastDynamicUpdate >= srcInfo->lastDynamicUpdate)
					return false;
				if (checkSuperseded && _LatteTexture_IsSyncSuperseded(texture, dstSlice, dstMip, srcInfo->lastDynamicUpdate))
					return false;
				return true;
			};

			for (sint32 cSliceIndex = 0; cSliceIndex < mipSliceCount; )
			{
				if (!needsSync(cSliceIndex))
				{
					cSliceIndex++;
					continue;
				}
				sint32 runLen = 1;
				if (canBatchSlices)
				{
					while (cSliceIndex + runLen < mipSliceCount && needsSync(cSliceIndex + runLen))
						runLen++;
				}
				const sint32 srcSlice0 = dstIsBase ? cSliceIndex : (texRel->baseSliceIndex + cSliceIndex);
				const sint32 dstSlice0 = dstIsBase ? (texRel->baseSliceIndex + cSliceIndex) : cSliceIndex;
				LatteTexture_SyncSlice(srcTexture, srcSlice0, srcMip, texture, dstSlice0, dstMip, runLen);
				for (sint32 k = 0; k < runLen; k++)
				{
					const sint32 srcSlice = srcSlice0 + k;
					const sint32 dstSlice = dstSlice0 + k;
					LatteTextureSliceMipInfo* srcInfo = srcTexture->sliceMipInfo + srcTexture->GetSliceMipArrayIndex(srcSlice, srcMip);
					LatteTextureSliceMipInfo* dstInfo = texture->sliceMipInfo + texture->GetSliceMipArrayIndex(dstSlice, dstMip);
					dstInfo->lastDynamicUpdate = srcInfo->lastDynamicUpdate;
					if (srcTexture->isUpdatedOnGPU)
						LatteTC_FlagSliceAsGPUUpdated(texture, dstInfo->sliceIndex, dstInfo->mipIndex);
				}
				cSliceIndex += runLen;
			}
		}
	}
}

bool _LatteTexture_IsTileModeCompatible(LatteTexture* texture1, sint32 mipIndex1, LatteTexture* texture2, sint32 mipIndex2)
{
	if (mipIndex1 == 0 && mipIndex2 == 0)
		return texture1->tileMode == texture2->tileMode;

	LatteTextureSliceMipInfo* texture1SliceInfo = texture1->sliceMipInfo + texture1->GetSliceMipArrayIndex(0, mipIndex1);
	LatteTextureSliceMipInfo* texture2SliceInfo = texture2->sliceMipInfo + texture2->GetSliceMipArrayIndex(0, mipIndex2);
	if (texture1SliceInfo->tileMode == texture2SliceInfo->tileMode)
		return true;
	return false;
}

bool __LatteTexture_IsBlockedFormatRelation(LatteTexture* texture1, LatteTexture* texture2)
{
	if (texture1->isDepth && texture2->isDepth == false)
	{
		// necessary for Smash? (currently our depth to color copy always converts and the depth ends up in R only)
		if (texture1->format == Latte::E_GX2SURFFMT::D32_FLOAT && Latte::GetHWFormat(texture2->format) == Latte::E_HWFMT::HWFMT_8_8_8_8)
			return true;
	}

	// Vulkan has stricter rules
	if (g_renderer->GetType() == RendererAPI::Vulkan)
	{
		// found in Smash (Wii Fit Stage)
		if (texture1->format == Latte::E_GX2SURFFMT::D32_FLOAT && Latte::GetHWFormat(texture2->format) == Latte::E_HWFMT::HWFMT_8_24)
			return true;
	}

	return false;
}

bool LatteTexture_IsBlockedFormatRelation(LatteTexture* texture1, LatteTexture* texture2)
{
	if (__LatteTexture_IsBlockedFormatRelation(texture1, texture2))
		return true;
	return __LatteTexture_IsBlockedFormatRelation(texture2, texture1);
}

// ECD: two linear textures at the same address whose formats differ in texel size but whose rows have the same size in
// bytes (AC IV writes its occlusion map as R8 768 wide and blurs it as RGBA8 192 wide) share their bytes: the
// relation is tracked and synced with a byte copy. Without it the blur works on its own old result and the raw map
// leaves dark teeth along every edge
static bool LatteTexture_IsLinearReinterpretation(LatteTexture* t1, LatteTextureSliceMipInfo* s1, LatteTexture* t2, LatteTextureSliceMipInfo* s2)
{
	if (!LatteTexture_LinearReinterpretEnabled() || g_renderer->GetType() != RendererAPI::Vulkan)
		return false;
	auto isLinear = [](Latte::E_HWTILEMODE tm) { return tm == Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED || tm == Latte::E_HWTILEMODE::TM_LINEAR_GENERAL; };
	if (!isLinear(s1->tileMode) || !isLinear(s2->tileMode))
		return false;
	if (t1->isDepth || t2->isDepth || t1->IsCompressedFormat() || t2->IsCompressedFormat())
		return false;
	if (t1->overwriteInfo.hasResolutionOverwrite || t2->overwriteInfo.hasResolutionOverwrite || t1->overwriteInfo.hasFormatOverwrite || t2->overwriteInfo.hasFormatOverwrite)
		return false;
	const uint32 bpp1 = t1->GetBPP(), bpp2 = t2->GetBPP();
	if (bpp1 == bpp2 || bpp1 == 0 || bpp2 == 0 || (bpp1 & 7) || (bpp2 & 7))
		return false;
	return s1->pitch * bpp1 == s2->pitch * bpp2;
}

// called if two textures are known to overlap in memory
// this function then tries to figure out the details and registers the relation in texture*->list_compatibleRelations
void LatteTexture_TrackTextureRelation(LatteTexture* texture1, LatteTexture* texture2)
{
	// make sure texture 2 is always at texture 1 mip level 0 or beyond
	if (texture1->physAddress > texture2->physAddress)
		return LatteTexture_TrackTextureRelation(texture2, texture1);
	// check if this texture relation is already tracked
	ecd_assert_debug(texture1->physAddress != 0);
	ecd_assert_debug(texture2->physAddress != 0);
	for (auto& it : texture1->list_compatibleRelations)
	{
		if (it->baseTexture == texture1 && it->subTexture == texture2)
			return; // association already known
	}
	// check for blocked format combination
	if (LatteTexture_IsBlockedFormatRelation(texture1, texture2))
		return;

	if (texture1->physAddress == texture2->physAddress && false)
	{
		// both textures overlap at mip level 0
		ecd_assert_debug(texture1->swizzle == texture2->swizzle);
		ecd_assert_debug(texture1->tileMode == texture2->tileMode);
		if (LatteTexture_DoesWidthHeightMatch<false>(texture1->format, texture1->width, texture1->height, texture2->format, texture2->width, texture2->height))
		{
			ecd_assert_unimplemented();
		}
	}
	else
	{
		sint32 baseSliceIndex;
		sint32 baseMipIndex;
		if (texture1->physAddress == texture2->physAddress)
		{
			baseSliceIndex = 0;
			baseMipIndex = 0;
		}
		else
		{
			if (LatteTexture_GetSubtextureSliceAndMip(texture1, texture2, &baseSliceIndex, &baseMipIndex) == false)
			{
				// the smaller levels of a texture may lie below its first one
				if (LatteTexture_GetSubtextureSliceAndMip(texture2, texture1, &baseSliceIndex, &baseMipIndex) == false)
					return;
				std::swap(texture1, texture2);
				for (auto& it : texture1->list_compatibleRelations)
				{
					if (it->baseTexture == texture1 && it->subTexture == texture2)
						return; // association already known
				}
			}
		}
		sint32 sharedMipLevels = 1;
		// todo - support for multiple shared mip levels
		// check if pitch is compatible
		LatteTextureSliceMipInfo* texture1SliceInfo = texture1->sliceMipInfo + texture1->GetSliceMipArrayIndex(baseSliceIndex, baseMipIndex);
		LatteTextureSliceMipInfo* texture2SliceInfo = texture2->sliceMipInfo + texture2->GetSliceMipArrayIndex(0, 0);
		if (_LatteTexture_IsTileModeCompatible(texture1, baseMipIndex, texture2, 0) == false)
			return; // not compatible
		if (texture1SliceInfo->pitch != texture2SliceInfo->pitch && !LatteTexture_IsLinearReinterpretation(texture1, texture1SliceInfo, texture2, texture2SliceInfo))
			return; // not compatible
		// calculate compatible depth range
		sint32 baseRemainingDepth = texture1->GetMipDepth(baseMipIndex) - baseSliceIndex;
		ecd_assert_debug(baseRemainingDepth >= 0);
		sint32 compatibleDepthRange = std::min(baseRemainingDepth, texture2->depth);
		ecd_assert_debug(compatibleDepthRange > 0);

		// create association
		LatteTextureRelation* rel = (LatteTextureRelation*)malloc(sizeof(LatteTextureRelation));
		memset(rel, 0, sizeof(LatteTextureRelation));
		rel->baseTexture = texture1;
		rel->subTexture = texture2;
		rel->baseMipIndex = baseMipIndex;
		rel->baseSliceIndex = baseSliceIndex;
		rel->mipCount = sharedMipLevels;
		rel->sliceCount = compatibleDepthRange;
		rel->yOffset = 0; // todo
		texture1->list_compatibleRelations.push_back(rel);
		texture2->list_compatibleRelations.push_back(rel);
	}
}

void LatteTexture_TrackDataOverlap(LatteTexture* texture, LatteTextureSliceMipInfo* sliceMipInfo, TexMemOccupancyEntry& occupancy)
{
	// todo - handle tile thickness and z offset

	// todo - check address range overlap
	auto& occMipSliceInfo = occupancy.sliceMipInfo;

	if ((sliceMipInfo->addrEnd > occMipSliceInfo->addrStart && sliceMipInfo->addrStart < occMipSliceInfo->addrEnd) == false)
		return;

	// check if this overlap is already tracked
	for (auto& it : sliceMipInfo->list_dataOverlap)
	{
		if (it.destMipSliceInfo == occupancy.sliceMipInfo)
			return;
	}
	// register texture->dest
	LatteTextureSliceMipDataOverlap_t overlapEntry;
	overlapEntry.destMipSliceInfo = occupancy.sliceMipInfo;
	overlapEntry.destTexture = occupancy.sliceMipInfo->texture;
	sliceMipInfo->list_dataOverlap.push_back(overlapEntry);
	// register dest->texture
	LatteTextureSliceMipDataOverlap_t overlapEntry2;
	overlapEntry2.destMipSliceInfo = sliceMipInfo;
	overlapEntry2.destTexture = sliceMipInfo->texture;
	occupancy.sliceMipInfo->list_dataOverlap.push_back(overlapEntry2);
}

void _LatteTexture_RemoveDataOverlapTracking(LatteTexture* texture, LatteTextureSliceMipInfo* sliceMipInfo, LatteTextureSliceMipDataOverlap_t& dataOverlap)
{
	LatteTexture* destTexture = dataOverlap.destTexture;
	LatteTextureSliceMipInfo* destSliceMipInfo = dataOverlap.destMipSliceInfo;
	// delete from dest
	for (auto it = destSliceMipInfo->list_dataOverlap.begin(); it != destSliceMipInfo->list_dataOverlap.end();)
	{
		if (it->destTexture == texture)
			it = destSliceMipInfo->list_dataOverlap.erase(it);
		else if (it->destTexture == destTexture)
			ecd_assert_unimplemented();
		else
			it++;
	}
}

void LatteTexture_DeleteDataOverlapTracking(LatteTexture* texture, LatteTextureSliceMipInfo* sliceMipInfo)
{
	for(auto& it : sliceMipInfo->list_dataOverlap)
		_LatteTexture_RemoveDataOverlapTracking(texture, sliceMipInfo, it);
	sliceMipInfo->list_dataOverlap.resize(0);
}

void LatteTexture_DeleteDataOverlapTracking(LatteTexture* texture)
{
	sint32 mipLevels = texture->mipLevels;
	sint32 sliceCount = texture->depth;
	for (sint32 mipIndex = 0; mipIndex < mipLevels; mipIndex++)
	{
		sint32 mipSliceCount;
		if (texture->Is3DTexture())
			mipSliceCount = std::max(1, sliceCount >> mipIndex);
		else
			mipSliceCount = sliceCount;
		for (sint32 sliceIndex = 0; sliceIndex < mipSliceCount; sliceIndex++)
		{
			LatteTextureSliceMipInfo* sliceMipInfo = texture->sliceMipInfo + texture->GetSliceMipArrayIndex(sliceIndex, mipIndex);
			LatteTexture_DeleteDataOverlapTracking(texture, sliceMipInfo);
		}
	}
}

void LatteTexture_GatherTextureRelations(LatteTexture* texture)
{
	for (sint32 mipIndex = 0; mipIndex < texture->mipLevels; mipIndex++)
	{
		sint32 mipSliceCount;
		if (texture->Is3DTexture())
			mipSliceCount = std::max(1, texture->depth >> mipIndex);
		else
			mipSliceCount = texture->depth;
		for (sint32 sliceIndex = 0; sliceIndex < mipSliceCount; sliceIndex++)
		{
			LatteTextureSliceMipInfo* sliceMipInfo = texture->sliceMipInfo + texture->GetSliceMipArrayIndex(sliceIndex, mipIndex);
			loopItrMemOccupancyBuckets(sliceMipInfo->addrStart, sliceMipInfo->addrEnd)
			{
				for (auto& occupancy : list_texMemOccupancyBucket[bucketIndex])
				{
					LatteTexture* itrTexture = occupancy.sliceMipInfo->texture;
					if (itrTexture == texture)
						continue; // ignore self
					if (sliceMipInfo->addrEnd >= occupancy.addrStart && sliceMipInfo->addrStart < occupancy.addrEnd)
					{
						if (sliceMipInfo->addrStart == occupancy.addrStart && sliceMipInfo->subIndex == occupancy.sliceMipInfo->subIndex)
						{
							// overlapping with zero x/y offset
							if (sliceMipInfo->pitch == occupancy.sliceMipInfo->pitch && LatteTexture_IsTexelSizeCompatibleFormat(texture->format, itrTexture->format)
								&& sliceMipInfo->tileMode == occupancy.sliceMipInfo->tileMode &&
								LatteTexture_IsFormatViewCompatible(texture->format, itrTexture->format))
							{
								LatteTexture_TrackTextureRelation(texture, itrTexture);
							}
							else if (LatteTexture_IsLinearReinterpretation(texture, sliceMipInfo, itrTexture, occupancy.sliceMipInfo))
							{
								LatteTexture_TrackTextureRelation(texture, itrTexture);
							}
							else
							{
								// pitch not compatible or format not compatible
							}
						}
						else
						{
							LatteTexture_TrackDataOverlap(texture, sliceMipInfo, occupancy);
						}
					}
				}
			}
		}
	}
}

void LatteTexture_DeleteTextureRelations(LatteTexture* texture)
{
	while (texture->list_compatibleRelations.empty() == false)
	{
		LatteTextureRelation* rel = texture->list_compatibleRelations[0];
		rel->baseTexture->list_compatibleRelations.erase(std::find(rel->baseTexture->list_compatibleRelations.begin(), rel->baseTexture->list_compatibleRelations.end(), rel));
		rel->subTexture->list_compatibleRelations.erase(std::find(rel->subTexture->list_compatibleRelations.begin(), rel->subTexture->list_compatibleRelations.end(), rel));
		free(rel);
	}
	texture->list_compatibleRelations.clear();
}

enum VIEWCOMPATIBILITY
{
	VIEW_COMPATIBLE, // subtexture can be represented as view into base texture
	VIEW_BASE_TOO_SMALL, // base texture must be extended (depth or mip levels) to fit sub texture
	VIEW_NOT_COMPATIBLE,
};

bool IsDimensionCompatibleForGX2View(Latte::E_DIM baseDim, Latte::E_DIM viewDim)
{
	// Note that some combinations depend on the exact view/slice index and count which we currently ignore (like a 3D view of a 3D texture)
	bool isCompatible =
		(baseDim == viewDim) ||
		(baseDim == Latte::E_DIM::DIM_CUBEMAP && viewDim == Latte::E_DIM::DIM_2D) ||
		(baseDim == Latte::E_DIM::DIM_2D && viewDim == Latte::E_DIM::DIM_2D_ARRAY) ||
		(baseDim == Latte::E_DIM::DIM_2D_ARRAY && viewDim == Latte::E_DIM::DIM_2D) ||
		(baseDim == Latte::E_DIM::DIM_CUBEMAP && viewDim == Latte::E_DIM::DIM_2D_ARRAY) ||
		(baseDim == Latte::E_DIM::DIM_2D_ARRAY && viewDim == Latte::E_DIM::DIM_CUBEMAP) ||
		(baseDim == Latte::E_DIM::DIM_3D && viewDim == Latte::E_DIM::DIM_2D_ARRAY);
	if(isCompatible)
		return true;
	// these combinations have been seen in use by games and are considered incompatible:
	// (baseDim == Latte::E_DIM::DIM_2D_ARRAY && viewDim == Latte::E_DIM::DIM_3D) -> Not allowed on OpenGL
	// (baseDim == Latte::E_DIM::DIM_2D && viewDim == Latte::E_DIM::DIM_2D_MSAA)
	// (baseDim == Latte::E_DIM::DIM_2D && viewDim == Latte::E_DIM::DIM_1D)
	// (baseDim == Latte::E_DIM::DIM_2D && viewDim == Latte::E_DIM::DIM_3D)
	// (baseDim == Latte::E_DIM::DIM_3D && viewDim == Latte::E_DIM::DIM_2D)
	// (baseDim == Latte::E_DIM::DIM_3D && viewDim == Latte::E_DIM::DIM_3D) -> Only compatible if the same depth and shared at mip/slice 0
	// (baseDim == Latte::E_DIM::DIM_2D && viewDim == Latte::E_DIM::DIM_CUBEMAP)
	// (baseDim == Latte::E_DIM::DIM_2D_MSAA && viewDim == Latte::E_DIM::DIM_2D)
	// (baseDim == Latte::E_DIM::DIM_1D && viewDim == Latte::E_DIM::DIM_2D)
	return false;
}

VIEWCOMPATIBILITY LatteTexture_CanTextureBeRepresentedAsView(LatteTexture* baseTexture, uint32 physAddr, sint32 width, sint32 height, sint32 pitch, Latte::E_DIM dimView, Latte::E_GX2SURFFMT format, bool isDepth, sint32 firstMip, sint32 numMip, sint32 firstSlice, sint32 numSlice, sint32& relativeMipIndex, sint32& relativeSliceIndex)
{
	relativeMipIndex = 0;
	relativeSliceIndex = 0;
	if (baseTexture->overwriteInfo.hasFormatOverwrite)
	{
		// if the base format is overwritten, then we only allow aliasing if the view format matches the base format
		if (baseTexture->format != format)
			return VIEW_NOT_COMPATIBLE;
	}
	if (LatteTexture_IsFormatViewCompatible(baseTexture->format, format) == false)
		return VIEW_NOT_COMPATIBLE;
	if (!g_renderer->texture_isViewFormatCompatible(baseTexture, format, isDepth))
		return VIEW_NOT_COMPATIBLE; // separate texture, synchronized by copies
	if (baseTexture->physAddress == physAddr && baseTexture->pitch == pitch)
	{
		if (baseTexture->isDepth != isDepth)
			return VIEW_NOT_COMPATIBLE; // depth and non-depth formats are never compatible (on OpenGL)
		if (!LatteTexture_IsTexelSizeCompatibleFormat(baseTexture->format, format) || baseTexture->width != width || baseTexture->height != height)
			return VIEW_NOT_COMPATIBLE;
		// 3D views are only compatible on Vulkan if they match the base texture in regards to mip and slice count
		bool isCompatible3DView = dimView == Latte::E_DIM::DIM_3D && baseTexture->dim == dimView && firstSlice == 0 && firstMip == 0 && baseTexture->mipLevels == numMip && baseTexture->depth == numSlice;
		if (!isCompatible3DView && !IsDimensionCompatibleForGX2View(baseTexture->dim, dimView))
			return VIEW_NOT_COMPATIBLE;
		if (baseTexture->isDepth && baseTexture->format != format)
		{
			// depth view with different format
			ecdLog_logDebug(LogType::Force, "_createMapping(): Incompatible depth view format");
			return VIEW_NOT_COMPATIBLE;
		}

		// AMD has a bug on OpenGL where it ignores the internal format of texture views when they are bound as render targets,
		// as a result we cant use texture views when they have a different format
		if (baseTexture->format != format && !LatteTexture_IsSrgbPair(baseTexture->format, format))
			return VIEW_NOT_COMPATIBLE;

		if ((firstMip + numMip) > baseTexture->mipLevels || (firstSlice + numSlice) > baseTexture->depth)
		{
			// view has more slices or mips than existing texture
			return VIEW_BASE_TOO_SMALL;

		}
		return VIEW_COMPATIBLE;
	}
	else
	{
		if (numMip > 1)
			return VIEW_NOT_COMPATIBLE;
		if (baseTexture->Is3DTexture())
			return VIEW_NOT_COMPATIBLE; // todo - add support for mapping views into 3D textures

		// if phys address or pitch differs then it might be pointing to a mip
		for (sint32 m = 0; m < baseTexture->mipLevels; m++)
		{
			auto sliceMipInfo = baseTexture->sliceMipInfo + baseTexture->GetSliceMipArrayIndex(0, m);
			// check pitch
			if(sliceMipInfo->pitch != pitch)
				continue;
			// check all slices
			if(LatteAddrLib::TM_IsThickAndMacroTiled(baseTexture->tileMode))
				continue; // todo - check only every 4th slice?
			for (sint32 s=0; s<baseTexture->GetMipDepth(m); s++)
			{
				sliceMipInfo = baseTexture->sliceMipInfo + baseTexture->GetSliceMipArrayIndex(s, m);
				if (sliceMipInfo->addrStart != physAddr || sliceMipInfo->pitch != pitch)
					continue;

				if (baseTexture->isDepth != isDepth)
					return VIEW_NOT_COMPATIBLE;
				if (baseTexture->GetMipWidth(m) != width || baseTexture->GetMipHeight(m) != height)
					return VIEW_NOT_COMPATIBLE;
				if (!LatteTexture_IsTexelSizeCompatibleFormat(baseTexture->format, format) )
					return VIEW_NOT_COMPATIBLE;

				if (!IsDimensionCompatibleForGX2View(baseTexture->dim, dimView))
					return VIEW_NOT_COMPATIBLE;
				if (baseTexture->isDepth && baseTexture->format != format)
				{
					// depth view with different format
					ecdLog_logDebug(LogType::Force, "_createMapping(): Incompatible depth view format");
					return VIEW_NOT_COMPATIBLE;
				}

				// AMD has a bug on OpenGL where it ignores the internal format of texture views when they are bound as render targets,
				// as a result we cant use texture views when they have a different format
				if (baseTexture->format != format && !LatteTexture_IsSrgbPair(baseTexture->format, format))
					return VIEW_NOT_COMPATIBLE;

				if ((m + firstMip + numMip) > baseTexture->mipLevels || (s + firstSlice + numSlice) > baseTexture->depth)
				{
					relativeMipIndex = m;
					relativeSliceIndex = s;
					return VIEW_BASE_TOO_SMALL;
				}
				relativeMipIndex = m;
				relativeSliceIndex = s;
				return VIEW_COMPATIBLE;
			}
		}
	}
	return VIEW_NOT_COMPATIBLE;
}

// deletes any related textures that have become redundant (aka textures that can also be represented entirely as a view into the new texture)
void LatteTexture_DeleteAbsorbedSubtextures(LatteTexture* texture)
{
	for(size_t i=0; i<texture->list_compatibleRelations.size(); )
	{
		LatteTextureRelation* textureRelation = texture->list_compatibleRelations[i];
		LatteTexture* relatedTexture = (textureRelation->baseTexture!=texture)? textureRelation->baseTexture:textureRelation->subTexture;

		sint32 relativeMipIndex;
		sint32 relativeSliceIndex;
		if (LatteTexture_CanTextureBeRepresentedAsView(texture, relatedTexture->physAddress, relatedTexture->width, relatedTexture->height, relatedTexture->pitch, relatedTexture->dim, relatedTexture->format, relatedTexture->isDepth, 0, relatedTexture->mipLevels, 0, relatedTexture->depth, relativeMipIndex, relativeSliceIndex) == VIEW_COMPATIBLE)
		{
			LatteTexture_Delete(relatedTexture); // its relation goes from the list too
			LatteGPUState.repeatTextureInitialization = true;
		}
		else
			i++;
	}
}

void LatteTexture_RecreateTextureWithDifferentMipSliceCount(LatteTexture* texture, MPTR physMipAddr, sint32 newMipCount, sint32 newDepth)
{
	Latte::E_DIM newDim = texture->dim;
	if (newDim == Latte::E_DIM::DIM_2D && newDepth > 1)
		newDim = Latte::E_DIM::DIM_2D_ARRAY;
	else if (newDim == Latte::E_DIM::DIM_1D && newDepth > 1)
		newDim = Latte::E_DIM::DIM_1D_ARRAY;
	LatteTextureView* view = LatteTexture_CreateTexture(newDim, texture->physAddress, physMipAddr, texture->format, texture->width, texture->height, newDepth, texture->pitch, newMipCount, texture->swizzle, texture->tileMode, texture->isDepth);
	if (view->baseTexture->mipLevels <= 1 && physMipAddr == MPTR_NULL && newMipCount > 1)
		ecdLog_log(LogType::Force, "LatteTexture: recreate {:08x} fmt {:04x} {}x{}x{} mips {}->{} without a mip address (base got {} mips)",
			texture->physAddress, (uint32)texture->format, texture->width, texture->height, newDepth, texture->mipLevels, newMipCount, view->baseTexture->mipLevels);
	ecd_assert(!(view->baseTexture->mipLevels <= 1 && physMipAddr == MPTR_NULL && newMipCount > 1));
	// copy data from old texture if its dynamically updated
	if (texture->isUpdatedOnGPU)
	{
		LatteTexture_copyData(texture, view->baseTexture, texture->mipLevels, texture->depth);
		LatteTC_FlagSliceAsGPUUpdated(view->baseTexture, view->firstSlice, view->firstMip);
	}
	// remove old texture
	LatteTexture_Delete(texture);
	// gather texture relations for new texture
	LatteTexture_GatherTextureRelations(view->baseTexture);
	LatteTexture_UpdateTextureFromDynamicChanges(view->baseTexture);
	// todo - inherit 'isUpdatedOnGPU' flag for each mip/slice

	// delete any individual smaller slices/mips that have become redundant
	LatteTexture_DeleteAbsorbedSubtextures(view->baseTexture);
}

// A target is known to the GPU with its size in whole tiles (1152x656), a texture with its real one (1152x648). As two images
// every picture that is drawn and then sampled is copied. So draw into the one that is sampled, when the draw stays inside it.
// perf/tuning.txt unpadded_targets=0: as before
LatteTextureView* LatteTexture_FindUnpadded(LatteTextureView* padded, uint32 usedWidth, uint32 usedHeight)
{
	static const sint64 s_unpadded = PerfLog::Tunable("unpadded_targets", 1);
	const LatteTexture* target = padded->baseTexture;
	if (!PerfLog::Rule(s_unpadded) || padded->firstMip != 0)
		return padded;
	LatteTexture* best = nullptr;
	for (const LatteTextureRelation* relation : target->list_compatibleRelations)
	{
		LatteTexture* other = relation->baseTexture == target ? relation->subTexture : relation->baseTexture;
		if (other->physAddress != target->physAddress || other->pitch != target->pitch || other->tileMode != target->tileMode || other->isDepth != target->isDepth ||
			(other->format != target->format && !LatteTexture_IsSrgbPair(other->format, target->format)) || relation->baseMipIndex != 0 || relation->baseSliceIndex != 0)
			continue;
		// only the padding of a tile may be missing
		if (other->width > target->width || other->height > target->height || target->width - other->width >= 128 || target->height - other->height >= 32)
			continue;
		if ((other->width < target->width && usedWidth > (uint32)other->width) || (other->height < target->height && usedHeight > (uint32)other->height))
			continue;
		if (padded->firstSlice >= other->depth || other->Is3DTexture() || other->enableReadback != target->enableReadback || !LatteTexture_doesEffectiveRescaleRatioMatch(other, 0, padded->baseTexture, 0))
			continue;
		if (!best || (sint64)other->width * other->height < (sint64)best->width * best->height)
			best = other;
	}
	if (!best || (best->width == target->width && best->height == target->height))
		return padded;
	if (LatteTextureView* view = LatteTextureViewLookupCache::lookupSliceEx(best->physAddress, best->width, best->height, best->pitch, 0, padded->firstSlice, padded->format, best->isDepth); view && view->numSlice == 1 && view->numMip == 1 && view->baseTexture == best)
		return view;
	return best->GetOrCreateView(Latte::E_DIM::DIM_2D, padded->format, 0, 1, padded->firstSlice, 1);
}

// Then nobody looks at the padded image, and clearing both costs twice. So a clear of the padded one is only noted down.
// Whoever needs it makes up for that and copies the rest from the other image, as after a draw.
// False: it has to be cleared
bool LatteTexture_MissClear(LatteTexture* texture, bool depth, bool stencil, float depthValue, uint8 stencilValue)
{
	if (!texture->isDrawnUnpadded || texture->depth != 1 || texture->mipLevels != 1 || LatteTexture_FindUnpadded(texture->baseView, 0, 0) == texture->baseView)
		return false;
	auto& missed = texture->missedClear;
	if (depth)
		missed.depth = true, missed.depthValue = depthValue;
	if (stencil)
		missed.stencil = true, missed.stencilValue = stencilValue;
	texture->reloadFromDynamicTextures = true;
	return true;
}

void LatteTexture_MakeUpForClear(LatteTexture* texture)
{
	if (const auto missed = std::exchange(texture->missedClear, {}); missed.depth || missed.stencil)
		g_renderer->texture_clearDepthSlice(texture, 0, 0, missed.depth, missed.stencil, missed.depthValue, missed.stencilValue);
}

// The game keeps the first level of the texture and has put the smaller ones somewhere else. The addresses of all levels are
// part of the texture, so it is made anew
LatteTexture* LatteTexture_MoveMips(LatteTexture* texture, MPTR physMipAddress)
{
	LatteTexture* moved = LatteTexture_CreateTexture(texture->dim, texture->physAddress, physMipAddress, texture->format, texture->width, texture->height, texture->depth, texture->pitch, texture->mipLevels, texture->swizzle, texture->tileMode, texture->isDepth)->baseTexture;
	bool isFirstLevelFromGPU = false;
	for (sint32 slice = 0; slice < texture->depth && texture->isUpdatedOnGPU; slice++)
		isFirstLevelFromGPU |= texture->sliceMipInfo[texture->GetSliceMipArrayIndex(slice, 0)].lastDynamicUpdate != 0;
	if (isFirstLevelFromGPU)
	{
		LatteTexture_copyData(texture, moved, 1, texture->depth);
		LatteTC_FlagSliceAsGPUUpdated(moved, 0, 0);
	}
	LatteTexture_Delete(texture);
	LatteTexture_GatherTextureRelations(moved);
	LatteTexture_UpdateTextureFromDynamicChanges(moved);
	LatteTexture_DeleteAbsorbedSubtextures(moved);
	return moved;
}

// create new texture representation
// if allowCreateNewDataTexture is true, a new texture will be created if necessary. If it is false, only existing textures may be used, except if a data-compatible version of the requested texture already exists and it's not view compatible (todo - we should differentiate between Latte compatible views and renderer compatible)
// the returned view will map to the provided mip and slice range within the created texture, this is to match the behavior of lookupSliceEx
LatteTextureView* LatteTexture_CreateMapping(MPTR physAddr, MPTR physMipAddr, sint32 width, sint32 height, sint32 depth, sint32 pitch, Latte::E_HWTILEMODE tileMode, uint32 swizzle, sint32 firstMip, sint32 numMip, sint32 firstSlice, sint32 numSlice, Latte::E_GX2SURFFMT format, Latte::E_DIM dimBase, Latte::E_DIM dimView, bool isDepth, bool allowCreateNewDataTexture)
{
	if (format == Latte::E_GX2SURFFMT::INVALID_FORMAT)
	{
		ecdLog_logDebug(LogType::Force, "LatteTexture_CreateMapping(): Invalid format");
		return nullptr;
	}
	// note: When creating an existing texture, we only allow mip and slice expansion at the end
	ecd_assert_debug(depth);

	ecd_assert_debug(!(depth > 1 && dimBase == Latte::E_DIM::DIM_2D));
	ecd_assert_debug(!(numSlice > 1 && dimView == Latte::E_DIM::DIM_2D));
	// todo, depth and numSlice are redundant

	sint32 sliceCount = firstSlice + numSlice;
	boost::container::small_vector<LatteTexture*, 16> list_overlappingTextures;
	for (sint32 sliceIndex = 0; sliceIndex < sliceCount; sliceIndex++)
	{
		sint32 mipIndex = 0;
		uint32 calcSliceAddrStart;
		uint32 calcSliceSize;
		sint32 calcSubSliceIndex;
		LatteAddrLib::CalculateMipAndSliceAddr(physAddr, physMipAddr, format, width, height, depth, dimBase, tileMode, swizzle, 0, mipIndex, sliceIndex, &calcSliceAddrStart, &calcSliceSize, &calcSubSliceIndex);
		uint32 calcSliceAddrEnd = calcSliceAddrStart + calcSliceSize;
		// attempt to create view in already existing texture first (we may have to recreate the texture with new specifications)
		loopItrMemOccupancyBuckets(calcSliceAddrStart, calcSliceAddrEnd)
		{
			for (auto& occupancy : list_texMemOccupancyBucket[bucketIndex])
			{
				if (calcSliceAddrEnd >= occupancy.addrStart && calcSliceAddrStart < occupancy.addrEnd)
				{
					if (calcSliceAddrStart == occupancy.addrStart)
					{
						// overlapping with zero x/y offset
						if (std::find(list_overlappingTextures.begin(), list_overlappingTextures.end(), occupancy.sliceMipInfo->texture) == list_overlappingTextures.end())
						{
							list_overlappingTextures.push_back(occupancy.sliceMipInfo->texture);
						}
					}
					else
					{
						// overlapping but not matching directly
						// todo - check if they match with a y offset
					}
				}
			}
		}
	}
	// try to merge textures if possible
	for (auto& tex : list_overlappingTextures)
	{
		sint32 relativeMipIndex;
		sint32 relativeSliceIndex;
		VIEWCOMPATIBILITY viewCompatibility = LatteTexture_CanTextureBeRepresentedAsView(tex, physAddr, width, height, pitch, dimView, format, isDepth, firstMip, numMip, firstSlice, numSlice, relativeMipIndex, relativeSliceIndex);
		if (viewCompatibility == VIEW_NOT_COMPATIBLE)
		{
			allowCreateNewDataTexture = true;
			continue;
		}
		if (viewCompatibility == VIEW_BASE_TOO_SMALL)
		{
			if (relativeMipIndex != 0 || relativeSliceIndex != 0)
			{
				// not yet supported
				allowCreateNewDataTexture = true;
				continue;
			}
			// new mapping has more slices/mips than known texture -> expand texture
			sint32 newDepth = std::max(relativeSliceIndex + firstSlice + numSlice, std::max(depth, tex->depth));
			sint32 newMipCount = std::max(relativeMipIndex + firstMip + numMip, tex->mipLevels);
			uint32 newPhysMipAddr;
			if ((relativeMipIndex + firstMip + numMip) > 1)
			{
				newPhysMipAddr = physMipAddr;
			}
			else
			{
				newPhysMipAddr = tex->physMipAddress;
			}
			LatteTexture_RecreateTextureWithDifferentMipSliceCount(tex, newPhysMipAddr, newMipCount, newDepth);
			return LatteTexture_CreateMapping(physAddr, physMipAddr, width, height, depth, pitch, tileMode, swizzle, firstMip, numMip, firstSlice, numSlice, format, dimBase, dimView, isDepth);
		}
		else if(viewCompatibility == VIEW_COMPATIBLE)
		{
			LatteTextureView* view = tex->GetOrCreateView(dimView, format, relativeMipIndex + firstMip, numMip, relativeSliceIndex + firstSlice, numSlice);
			if (relativeMipIndex != 0 || relativeSliceIndex != 0)
			{
				// for accesses to mips/slices using a physAddress offset we manually need to create a new view lookup
				// by default views only create a lookup for the base texture physAddress
				view->CreateLookupForSubTexture(relativeMipIndex, relativeSliceIndex);
#ifdef ECD_DEBUG_ASSERT
				LatteTextureView* testView = LatteTextureViewLookupCache::lookup(physAddr, width, height, depth, pitch, firstMip, numMip, firstSlice, numSlice, format, dimView);
				ecd_assert(testView);
#endif
			}
			return view;
		}
		else
		{
			ecd_assert_debug(false);
		}
	}
	// create new texture
	if (allowCreateNewDataTexture == false)
		return nullptr;
	LatteTextureView* view = LatteTexture_CreateTexture(dimBase, physAddr, physMipAddr, format, width, height, depth, pitch, firstMip + numMip, swizzle, tileMode, isDepth);
	LatteTexture* newTexture = view->baseTexture;
	LatteTexture_GatherTextureRelations(view->baseTexture);
	LatteTexture_UpdateTextureFromDynamicChanges(view->baseTexture);
	// delete any individual smaller slices/mips that have become redundant
	LatteTexture_DeleteAbsorbedSubtextures(view->baseTexture);
	// create view
	sint32 relativeMipIndex;
	sint32 relativeSliceIndex;
	VIEWCOMPATIBILITY viewCompatibility = LatteTexture_CanTextureBeRepresentedAsView(newTexture, physAddr, width, height, pitch, dimView, format, isDepth, firstMip, numMip, firstSlice, numSlice, relativeMipIndex, relativeSliceIndex);
	if (viewCompatibility != VIEW_COMPATIBLE)
		ecdLog_log(LogType::Force, "LatteTexture: new texture {:08x} (mip {:08x}) fmt {:04x} {}x{}x{} pitch {} tile {} dim {}/{} mips {}+{} slices {}+{} depth {} is not view compatible ({}); base {}x{}x{} fmt {:04x} mips {}",
			physAddr, physMipAddr, (uint32)format, width, height, depth, pitch, (uint32)tileMode, (uint32)dimBase, (uint32)dimView, firstMip, numMip, firstSlice, numSlice, isDepth,
			(int)viewCompatibility, newTexture->width, newTexture->height, newTexture->depth, (uint32)newTexture->format, newTexture->mipLevels);
	ecd_assert(viewCompatibility == VIEW_COMPATIBLE);
	return view->baseTexture->GetOrCreateView(dimView, format, relativeMipIndex + firstMip, numMip, relativeSliceIndex + firstSlice, numSlice);
}

LatteTextureView* LatteTC_LookupTextureByData(MPTR physAddr, sint32 width, sint32 height, sint32 pitch, sint32 firstMip, sint32 numMip, sint32 firstSlice, sint32 numSlice, sint32* searchIndex)
{
	ecd_assert_debug(firstMip == 0);
	sint32 cSearchIndex = 0;
	loopItrMemOccupancyBuckets(physAddr, physAddr+1)
	{
		auto& bucket = list_texMemOccupancyBucket[bucketIndex];
		for (sint32 i = 0; i < bucket.size(); i++)
		{
			if (bucket[i].addrStart == physAddr)
			{
				LatteTexture* tex = bucket[i].sliceMipInfo->texture;
				if (tex->physAddress == physAddr && tex->pitch == pitch)
				{
					if (firstSlice >= 0 && firstSlice < (tex->depth))
					{
						if (cSearchIndex >= *searchIndex)
						{
							(*searchIndex)++;
							return tex->baseView;
						}
						cSearchIndex++;
					}
				}
			}
		}
	}

	return nullptr;
}

void LatteTC_LookupTexturesByPhysAddr(MPTR physAddr, std::vector<LatteTexture*>& list_textures)
{
	sint32 cSearchIndex = 0;
	loopItrMemOccupancyBuckets(physAddr, physAddr + 1)
	{
		for (sint32 i = 0; i < list_texMemOccupancyBucket[bucketIndex].size(); i++)
		{
			if (list_texMemOccupancyBucket[bucketIndex][i].addrStart == physAddr)
			{
				LatteTexture* tex = list_texMemOccupancyBucket[bucketIndex][i].sliceMipInfo->texture;
				if (tex->physAddress == physAddr)
				{
					vectorAppendUnique(list_textures, tex);
				}
			}
		}
	}
}

// return or create a view, requires existing base texture. Returns nullptr if it doesn't exist yet
LatteTextureView* LatteTC_GetTextureSliceViewOrTryCreate(MPTR srcImagePtr, MPTR srcMipPtr, Latte::E_GX2SURFFMT srcFormat, Latte::E_HWTILEMODE srcTileMode, uint32 srcWidth, uint32 srcHeight, uint32 srcDepth, uint32 srcPitch, uint32 srcSwizzle, uint32 srcSlice, uint32 srcMip, const bool requireExactResolution)
{
	LatteTextureView* sourceView;
	if(requireExactResolution == false)
		sourceView = LatteTextureViewLookupCache::lookupSliceMinSize(srcImagePtr, srcWidth, srcHeight, srcPitch, srcMip, srcSlice, srcFormat);
	else
		sourceView = LatteTextureViewLookupCache::lookupSlice(srcImagePtr, srcWidth, srcHeight, srcPitch, srcMip, srcSlice, srcFormat);
	if (sourceView)
		return sourceView;
	return LatteTexture_CreateMapping(srcImagePtr, srcMipPtr, srcWidth, srcHeight, srcDepth, srcPitch, srcTileMode, srcSwizzle, srcMip, 1, srcSlice, 1, srcFormat, srcDepth > 1 ? Latte::E_DIM::DIM_2D_ARRAY : Latte::E_DIM::DIM_2D, Latte::E_DIM::DIM_2D, false, false);
}

void LatteTexture_UpdateDataToLatest(LatteTexture* texture)
{
	if (LatteTC_HasTextureChanged(texture))
	{
		LatteTC_ReportReload("memory changed, target or copy", texture, texture->swizzle, texture->physMipAddress);
		LatteTexture_ReloadData(texture);
	}

	if (texture->reloadFromDynamicTextures)
	{
		LatteTexture_UpdateCacheFromDynamicTextures(texture);
		texture->reloadFromDynamicTextures = false;
	}
}

LatteTextureSliceMipInfo* LatteTexture::GetSliceMipArrayEntry(sint32 sliceIndex, sint32 mipIndex)
{
	return sliceMipInfo + GetSliceMipArrayIndex(sliceIndex, mipIndex);
}

std::vector<LatteTexture*> sAllTextures; // entries can be nullptr
std::vector<size_t> sAllTextureFreeIndices;

void _AddTextureToGlobalList(LatteTexture* tex)
{
	if (sAllTextureFreeIndices.empty())
	{
		tex->globalListIndex = sAllTextures.size();
		sAllTextures.emplace_back(tex);
		return;
	}
	size_t index = sAllTextureFreeIndices.back();
	sAllTextureFreeIndices.pop_back();
	sAllTextures[index] = tex;
	tex->globalListIndex = index;
}

void _RemoveTextureFromGlobalList(LatteTexture* tex)
{
	ecd_assert_debug(tex->globalListIndex >= 0 && tex->globalListIndex < sAllTextures.size());
	ecd_assert_debug(sAllTextures[tex->globalListIndex] == tex);
	if (tex->globalListIndex + 1 == sAllTextures.size())
	{
		// if the index is at the end, make the list smaller instead of freeing the index
		sAllTextures.pop_back();
		return;
	}
	sAllTextures[tex->globalListIndex] = nullptr;
	sAllTextureFreeIndices.emplace_back(tex->globalListIndex);
}

std::vector<LatteTexture*>& LatteTexture::GetAllTextures()
{
	return sAllTextures;
}

bool LatteTexture_GX2FormatHasStencil(bool isDepth, Latte::E_GX2SURFFMT format)
{
	if (!isDepth)
		return false;
	return format == Latte::E_GX2SURFFMT::D24_S8_UNORM ||
		   format == Latte::E_GX2SURFFMT::D24_S8_FLOAT ||
		   format == Latte::E_GX2SURFFMT::D32_S8_FLOAT;
}

bool LatteTexture_ShouldEnableReadback(MPTR physAddress, Latte::E_GX2SURFFMT format, Latte::E_HWTILEMODE tileMode, uint32 width, uint32 height, uint32 depth, uint32 mipLevels, bool isDepth)
{
	bool isMEM1 = physAddress >= MEMORY_MEM1_AREA_ADDR && physAddress < (MEMORY_MEM1_AREA_ADDR + MEMORY_MEM1_AREA_SIZE);
	if (tileMode == Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED)
		return true;
	// small tiled render targets holding values read by the CPU
	if (tileMode == Latte::E_HWTILEMODE::TM_1D_TILED_THIN1 && !isDepth && depth == 1 && mipLevels == 1)
	{
		// Cars 3 exposure
		if (format == Latte::E_GX2SURFFMT::R32_FLOAT && width == 1 && height <= 8)
			return true;
		// Xenoblade Chronicles X luminance, 1x1 but allocated as 16x8
		if (format == Latte::E_GX2SURFFMT::R16_FLOAT && width == 16 && height == 8 && !isMEM1)
			return true;
	}
	else if (tileMode == Latte::E_HWTILEMODE::TM_2D_TILED_THIN1 && !isDepth && depth == 1 && mipLevels == 1)
	{
		// Tekken Tag 2 luminance texture, too generic to always enable it
		if (width == 64 && height == 64 && format == Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM && ActiveSettings::IsTekkenTagTournament2())
			return true;
	}
	return false;
}

LatteTexture::LatteTexture(Latte::E_DIM dim, MPTR physAddress, MPTR physMipAddress, Latte::E_GX2SURFFMT format, uint32 width, uint32 height, uint32 depth, uint32 pitch, uint32 mipLevels, uint32 swizzle,
	Latte::E_HWTILEMODE tileMode, bool isDepth)
{
	_AddTextureToGlobalList(this);
	if (depth < 1)
		depth = 1;
	// setup texture object
	this->physAddress = physAddress;
	this->dim = dim;
	this->format = format;
	this->width = width;
	this->height = height;
	this->depth = depth;
	this->swizzle = swizzle;
	this->pitch = pitch;
	this->mipLevels = mipLevels;
	this->tileMode = tileMode;
	this->isDepth = isDepth;
	this->hasStencil = LatteTexture_GX2FormatHasStencil(isDepth, format);
	this->physMipAddress = physMipAddress;
	this->lastUpdateEventCounter = LatteTexture_getNextUpdateEventCounter();
	this->lastWriteEventCounter = LatteTexture_getNextUpdateEventCounter();

	// handle graphic pack overwrite rules
	for (const auto& gp : GraphicPack2::GetActiveGraphicPacks())
	{
		for (const auto& rule : gp->GetTextureRules())
		{
			if (!rule.filter_settings.format_whitelist.empty() && std::find(rule.filter_settings.format_whitelist.begin(), rule.filter_settings.format_whitelist.end(), (uint32)format) == rule.filter_settings.format_whitelist.end())
				continue;

			if (!rule.filter_settings.format_blacklist.empty() && std::find(rule.filter_settings.format_blacklist.begin(), rule.filter_settings.format_blacklist.end(), (uint32)format) != rule.filter_settings.format_blacklist.end())
				continue;

			if (!rule.filter_settings.tilemode_whitelist.empty() && std::find(rule.filter_settings.tilemode_whitelist.begin(), rule.filter_settings.tilemode_whitelist.end(), (int)tileMode) == rule.filter_settings.tilemode_whitelist.end())
				continue;

			if (!rule.filter_settings.tilemode_blacklist.empty() && std::find(rule.filter_settings.tilemode_blacklist.begin(), rule.filter_settings.tilemode_blacklist.end(), (int)tileMode) != rule.filter_settings.tilemode_blacklist.end())
				continue;

			if (rule.filter_settings.width != -1 && rule.filter_settings.width != width)
				continue;
			if (rule.filter_settings.height != -1 && rule.filter_settings.height != height)
				continue;
			if (rule.filter_settings.depth != -1 && rule.filter_settings.depth != depth)
				continue;
			if (rule.filter_settings.inMEM1 == GraphicPack2::TextureRule::FILTER_SETTINGS::MEM1_FILTER::OUTSIDE && mmuRange_MEM1.containsAddress(this->physAddress))
				continue;
			if (rule.filter_settings.inMEM1 == GraphicPack2::TextureRule::FILTER_SETTINGS::MEM1_FILTER::INSIDE && !mmuRange_MEM1.containsAddress(this->physAddress))
				continue;

			this->overwriteInfo.width = width;
			this->overwriteInfo.height = height;
			this->overwriteInfo.depth = depth;

			if (rule.overwrite_settings.width != -1)
			{
				this->overwriteInfo.hasResolutionOverwrite = true;
				this->overwriteInfo.width = rule.overwrite_settings.width;
			}
			if (rule.overwrite_settings.height != -1)
			{
				this->overwriteInfo.hasResolutionOverwrite = true;
				this->overwriteInfo.height = rule.overwrite_settings.height;
			}
			if (rule.overwrite_settings.depth != -1)
			{
				this->overwriteInfo.hasResolutionOverwrite = true;
				this->overwriteInfo.depth = rule.overwrite_settings.depth;
			}
			if (rule.overwrite_settings.format != -1)
			{
				this->overwriteInfo.hasFormatOverwrite = true;
				this->overwriteInfo.format = rule.overwrite_settings.format;
			}
			if (rule.overwrite_settings.lod_bias != -1)
			{
				this->overwriteInfo.hasLodBias = true;
				this->overwriteInfo.lodBias = rule.overwrite_settings.lod_bias;
			}
			if (rule.overwrite_settings.relative_lod_bias != -1)
			{
				this->overwriteInfo.hasRelativeLodBias = true;
				this->overwriteInfo.relativeLodBias = rule.overwrite_settings.relative_lod_bias;
			}
			if (rule.overwrite_settings.anistropic_value != -1)
			{
				this->overwriteInfo.anisotropicLevel = rule.overwrite_settings.anistropic_value;
			}
		}
	}
	this->enableReadback = LatteTexture_ShouldEnableReadback(physAddress, format, tileMode, width, height, depth, mipLevels, isDepth);

	EmuCoreD_ChooseSize(*this);

	// calculate number of potential mip levels (from effective size)
	sint32 effectiveWidth = width;
	sint32 effectiveHeight = height;
	sint32 effectiveDepth = depth;
	if (this->overwriteInfo.hasResolutionOverwrite)
	{
		effectiveWidth = this->overwriteInfo.width;
		effectiveHeight = this->overwriteInfo.height;
		effectiveDepth = this->overwriteInfo.depth;
	}
	this->maxPossibleMipLevels = 1;
	if (dim != Latte::E_DIM::DIM_3D)
	{
		for (sint32 i = 0; i < 20; i++)
		{
			if ((effectiveWidth >> i) <= 1 && (effectiveHeight >> i) <= 1)
			{
				this->maxPossibleMipLevels = i + 1;
				break;
			}
		}
	}
	else
	{
		for (sint32 i = 0; i < 20; i++)
		{
			if ((effectiveWidth >> i) <= 1 && (effectiveHeight >> i) <= 1 && (effectiveDepth >> i) <= 1)
			{
				this->maxPossibleMipLevels = i + 1;
				break;
			}
		}
	}
}

LatteTexture::~LatteTexture()
{
	_RemoveTextureFromGlobalList(this);
	ecd_assert_debug(baseView == nullptr);
	ecd_assert_debug(views.empty());
};

// sync texture data between overlapping textures
void LatteTexture_UpdateCacheFromDynamicTextures(LatteTexture* textureDest)
{
	LatteTexture_MakeUpForClear(textureDest);
	LatteTexture_UpdateTextureFromDynamicChanges(textureDest);
}

void LatteTexture_MarkConnectedTexturesForReloadFromDynamicTextures(LatteTexture* texture)
{
	for (auto& it : texture->list_compatibleRelations)
	{
		LatteTexture* connectedTexture = (texture == it->baseTexture) ? it->subTexture : it->baseTexture;
		connectedTexture->reloadFromDynamicTextures = true;
	}
}

void LatteTexture_TrackTextureGPUWrite(LatteTexture* texture, uint32 slice, uint32 mip, uint64 eventCounter)
{
	LatteTexture_MarkDynamicTextureAsChanged(texture->baseView, slice, mip, eventCounter);
	LatteTC_FlagSliceAsGPUUpdated(texture, slice, mip);
	texture->lastUnflushedRTDrawcallIndex = LatteGPUState.drawCallCounter;
}
