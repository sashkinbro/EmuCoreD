#include "Cafe/OS/common/OSCommon.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "Cafe/HW/Latte/Core/LattePM4.h"
#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteDraw.h"
#include "Cafe/HW/Latte/Core/LatteAsyncCommands.h"
#include "Cafe/HW/Latte/Core/LatteSurfaceCopy.h"
#include "Cafe/HW/Latte/LatteAddrLib/LatteAddrLib.h"
#include "util/highresolutiontimer/HighResolutionTimer.h"
#include "GX2.h"
#include "GX2_Resource.h"
#include "GX2_Command.h"
#include "GX2_Misc.h"
#include <bit>

namespace
{
	constexpr uint32 TILE_SIZE = 8;		   // micro tiles have 8x8 pixels
	constexpr uint32 GROUP_BYTES = 256;	   // of macro tiled surfaces: as much goes to one pipe and bank
	constexpr uint32 PIPE_BANK_MASK = 0x700; // these bits of an address select them

	// One slice of a surface for copying. The address computation of a pixel is long, but within a micro tile only the
	// position in it changes, so it is done once for each tile
	class CopySlice
	{
	  public:
		CopySlice(uint8* data, uint32 height, uint32 pitch, uint32 depth, uint32 slice, uint32 swizzle, uint32 tileMode, uint32 bpp)
			: m_data(data), m_height(height), m_pitch(pitch), m_depth(depth), m_slice(slice), m_pipeSwizzle((swizzle >> 8) & 1), m_bankSwizzle((swizzle >> 9) & 3),
			  m_tileMode((Latte::E_HWTILEMODE)tileMode), m_bpp(bpp)
		{
			for (uint32 y = 0; y < TILE_SIZE; y++)
				for (uint32 x = 0; x < TILE_SIZE; x++)
					m_positions[y * TILE_SIZE + x] = IsLinear() ? (y * pitch + x) * bpp / 8 : LatteAddrLib::_ComputePixelIndexWithinMicroTile(x, y, slice, bpp, m_tileMode, 0) * bpp / 8;
		}

		bool IsLinear() const { return (uint32)m_tileMode <= 1; }

		void SelectTile(uint32 x, uint32 y)
		{
			const uint32 address = AddressOf(x, y);
			if (IsMacroTiled())
			{
				m_pipeBank = address & PIPE_BANK_MASK;
				m_base = (((address >> 11) << 8) | (address & (GROUP_BYTES - 1))) - m_positions[0];
			}
			else
				m_base = address - m_positions[0];
		}

		uint8* At(uint32 indexInTile) const { return AtPosition(m_positions[indexInTile]); }

		uint8* AtPosition(uint32 position) const
		{
			const uint32 offset = m_base + position;
			if (!IsMacroTiled())
				return m_data + offset;
			return m_data + (((offset & ~(GROUP_BYTES - 1)) << 3) | m_pipeBank | (offset & (GROUP_BYTES - 1)));
		}

		uint32 FirstPosition() const { return m_positions[0]; }

		// the pixels of a whole tile are in the same order in both, one after another
		bool HasSameTilesAs(const CopySlice& other) const
		{
			if (IsLinear() || other.IsLinear())
				return false;
			for (uint32 i = 0; i < TILE_SIZE * TILE_SIZE; i++)
				if (m_positions[i] - m_positions[0] != other.m_positions[i] - other.m_positions[0])
					return false;
			return true;
		}

		// how many pixels of a row follow each other in memory
		uint32 RunLength() const
		{
			uint32 length = 1;
			while (length < TILE_SIZE && m_positions[length] == m_positions[0] + length * m_bpp / 8)
				length++;
			return std::bit_floor(length);
		}

	  private:
		bool IsMacroTiled() const { return (uint32)m_tileMode >= 4; }

		uint32 AddressOf(uint32 x, uint32 y) const
		{
			if (IsLinear())
				return LatteAddrLib::ComputeSurfaceAddrFromCoordLinear(x, y, m_slice, 0, m_bpp, m_pitch, m_height, m_depth);
			if (!IsMacroTiled())
				return LatteAddrLib::ComputeSurfaceAddrFromCoordMicroTiled(x, y, m_slice, m_bpp, m_pitch, m_height, m_tileMode, false);
			return LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiled(x, y, m_slice, 0, m_bpp, m_pitch, m_height, 1, m_tileMode, false, m_pipeSwizzle, m_bankSwizzle);
		}

		uint8* m_data;
		uint32 m_height, m_pitch, m_depth, m_slice, m_pipeSwizzle, m_bankSwizzle;
		Latte::E_HWTILEMODE m_tileMode;
		uint32 m_bpp;
		uint32 m_base{}, m_pipeBank{};
		uint32 m_positions[TILE_SIZE * TILE_SIZE]; // in bytes
	};

	template<uint32 Bytes>
	void CopyRuns(CopySlice& src, CopySlice& dst, uint32 width, uint32 height, uint32 runLength)
	{
		const uint32 pixelBytes = Bytes / runLength;
		for (uint32 tileY = 0; tileY < height; tileY += TILE_SIZE)
		{
			const uint32 rows = std::min(TILE_SIZE, height - tileY);
			for (uint32 tileX = 0; tileX < width; tileX += TILE_SIZE)
			{
				const uint32 columns = std::min(TILE_SIZE, width - tileX);
				src.SelectTile(tileX, tileY);
				dst.SelectTile(tileX, tileY);
				for (uint32 y = 0; y < rows; y++)
				{
					uint32 x = 0;
					for (; x + runLength <= columns; x += runLength)
						memcpy(dst.At(y * TILE_SIZE + x), src.At(y * TILE_SIZE + x), Bytes);
					for (; x < columns; x++)
						memcpy(dst.At(y * TILE_SIZE + x), src.At(y * TILE_SIZE + x), pixelBytes);
				}
			}
		}
	}
}

void gx2SurfaceCopySoftware(
	uint8* inputData, sint32 surfSrcHeight, sint32 srcPitch, sint32 srcDepth, uint32 srcSlice, uint32 srcSwizzle, uint32 srcHwTileMode,
	uint8* outputData, sint32 surfDstHeight, sint32 dstPitch, sint32 dstDepth, uint32 dstSlice, uint32 dstSwizzle, uint32 dstHwTileMode,
	uint32 copyWidth, uint32 copyHeight, uint32 copyBpp)
{
	if (srcHwTileMode == 16)
		srcHwTileMode = 0;
	if (dstHwTileMode == 16)
		dstHwTileMode = 0;
	if (copyBpp != 8 && copyBpp != 16 && copyBpp != 32 && copyBpp != 64 && copyBpp != 128)
	{
		ecd_assert_debug(false);
		return;
	}
	CopySlice src(inputData, surfSrcHeight, srcPitch, srcDepth, srcSlice, srcSwizzle, srcHwTileMode, copyBpp);
	CopySlice dst(outputData, surfDstHeight, dstPitch, dstDepth, dstSlice, dstSwizzle, dstHwTileMode, copyBpp);

	if ((copyWidth % TILE_SIZE) == 0 && (copyHeight % TILE_SIZE) == 0 && src.HasSameTilesAs(dst))
	{
		const uint32 tileBytes = TILE_SIZE * TILE_SIZE * copyBpp / 8;
		const uint32 pieceBytes = std::min(tileBytes, GROUP_BYTES);
		for (uint32 y = 0; y < copyHeight; y += TILE_SIZE)
		{
			for (uint32 x = 0; x < copyWidth; x += TILE_SIZE)
			{
				src.SelectTile(x, y);
				dst.SelectTile(x, y);
				for (uint32 i = 0; i < tileBytes; i += pieceBytes)
					memcpy(dst.AtPosition(dst.FirstPosition() + i), src.AtPosition(src.FirstPosition() + i), pieceBytes);
			}
		}
		return;
	}
	const uint32 runLength = std::min(src.RunLength(), dst.RunLength());
	switch (runLength * copyBpp / 8)
	{
	case 1: CopyRuns<1>(src, dst, copyWidth, copyHeight, runLength); break;
	case 2: CopyRuns<2>(src, dst, copyWidth, copyHeight, runLength); break;
	case 4: CopyRuns<4>(src, dst, copyWidth, copyHeight, runLength); break;
	case 8: CopyRuns<8>(src, dst, copyWidth, copyHeight, runLength); break;
	case 16: CopyRuns<16>(src, dst, copyWidth, copyHeight, runLength); break;
	case 32: CopyRuns<32>(src, dst, copyWidth, copyHeight, runLength); break;
	case 64: CopyRuns<64>(src, dst, copyWidth, copyHeight, runLength); break;
	case 128: CopyRuns<128>(src, dst, copyWidth, copyHeight, runLength); break;
	}
}

// Surface copy handling is complicated because of having to simulate unified memory
// GX2CopySurface supports two modes:
// - When source or destination surface have a tilemode of LINEAR_SPECIAL (16) -> Copy is done synchronously on the CPU
// - In all other cases -> Copy is done on the GPU via draw commands

// But in ECD things are more complicated, we generally can't do pure CPU copies because a surface's texture data
// may only exist in VRAM right now. So we always need to delegate copying to the renderer thread (which has access to the texture cache)

// In ECD we thus handle it like this:
// For GX2 CPU copies -> Submit as async command to the renderer (will be processed asap) and stall until completed
// For GX2 GPU copies -> Submit as HLE command to Latte's command queue to be executed in order

void GX2CopySurfaceInternal(GX2Surface* srcSurface, uint32 srcMip, uint32 srcSlice, GX2Surface* dstSurface, uint32 dstMip, uint32 dstSlice)
{
	sint32 dstWidth = dstSurface->width;
	sint32 dstHeight = dstSurface->height;
	sint32 srcWidth = srcSurface->width;
	sint32 srcHeight = srcSurface->height;

	sint32 dstMipWidth = std::max(dstWidth>>dstMip, 1);
	sint32 dstMipHeight = std::max(dstHeight>>dstMip, 1);
	sint32 srcMipWidth = std::max(srcWidth>>srcMip, 1);
	sint32 srcMipHeight = std::max(srcHeight>>srcMip, 1);

	if( dstMipWidth != srcMipWidth || dstMipHeight != srcMipHeight )
	{
		ecdLog_logDebugOnce(LogType::Force, "GX2CopySurface: Mismatching mip resolution");
		return;
	}
	// handle format
	Latte::E_GX2SURFFMT srcFormat = srcSurface->format;
	Latte::E_GX2SURFFMT dstFormat = dstSurface->format;
	auto srcHwFormat = Latte::GetHWFormat(srcFormat);
	auto dstHwFormat = Latte::GetHWFormat(dstFormat);
	// get texture info
	LatteAddrLib::AddrSurfaceInfo_OUT surfOutSrc = {0};
	GX2::GX2CalculateSurfaceInfo(srcSurface, srcMip, &surfOutSrc);
	LatteAddrLib::AddrSurfaceInfo_OUT surfOutDst = {0};
	GX2::GX2CalculateSurfaceInfo(dstSurface, dstMip, &surfOutDst);
	// check parameters
	if (srcSurface->numLevels == 0)
	{
		debug_printf("GX2CopySurface(): mip count is 0\n");
		return;
	}
	// make sure formats are compatible
	if( surfOutSrc.bpp != surfOutDst.bpp )
	{
		ecdLog_logDebug(LogType::Force, "GX2CopySurface(): Format bpp mismatch (src=0x{:04x} dst=0x{:04x})", (sint32)srcFormat, (sint32)dstFormat);
		return;
	}
	// get input pointer
	ecd_assert(srcMip < srcSurface->numLevels);
	uint8* srcDataPtr = nullptr;
	if( srcMip == 0 )
		srcDataPtr = (uint8*)memory_getPointerFromVirtualOffset(srcSurface->imagePtr);
	else if( srcMip == 1 )
		srcDataPtr = (uint8*)memory_getPointerFromVirtualOffset(srcSurface->mipPtr);
	else
		srcDataPtr = (uint8*)memory_getPointerFromVirtualOffset(srcSurface->mipPtr + srcSurface->mipOffset[srcMip - 1]);
	// get output pointer
	ecd_assert(dstMip < dstSurface->numLevels);
	uint8* dstDataPtr = nullptr;
	if( dstMip == 0 )
		dstDataPtr = (uint8*)memory_getPointerFromVirtualOffset(dstSurface->imagePtr);
	else if( dstMip == 1 )
		dstDataPtr = (uint8*)memory_getPointerFromVirtualOffset(dstSurface->mipPtr);
	else
		dstDataPtr = (uint8*)memory_getPointerFromVirtualOffset(dstSurface->mipPtr + dstSurface->mipOffset[dstMip - 1]);
	// note: pitch is taken from surfOutSrc/surfOutDst, which may different from the pitch stored in the input surface structs
	uint32 srcPitch = surfOutSrc.pitch;
	Latte::E_GX2TILEMODE srcTilemode = (srcSurface->tileMode == Latte::E_GX2TILEMODE::TM_LINEAR_SPECIAL) ? srcSurface->tileMode.value() : (Latte::E_GX2TILEMODE)surfOutSrc.hwTileMode;
	Latte::E_GX2TILEMODE dstTilemode = (dstSurface->tileMode == Latte::E_GX2TILEMODE::TM_LINEAR_SPECIAL) ? dstSurface->tileMode.value() : (Latte::E_GX2TILEMODE)surfOutDst.hwTileMode;

	if (srcTilemode == Latte::E_GX2TILEMODE::TM_LINEAR_GENERAL)
	{
		// todo - why is this necessary? GX2CalculateSurfaceInfo should already handle this
		srcPitch = srcSurface->pitch >> srcMip;
		srcPitch = std::max<uint32>(srcPitch, 1);
	}
	uint32 copyWidth = std::max<uint32>(dstWidth>>dstMip, 1);
	uint32 copyHeight = std::max<uint32>(dstHeight>>dstMip, 1);

	ecd_assert(copyWidth <= std::max<uint32>(srcWidth>>srcMip, 1));
	ecd_assert(copyHeight <= std::max<uint32>(srcHeight>>srcMip, 1));

	ecdLog_log(LogType::GX2, "GX2CopySurface:");
	ecdLog_log(LogType::GX2,"srcSurface: imagePtr=0x{:08x} mipPtr=0x{:08x} swizzle=0x{:06x} width={} height={} depth={} pitch=0x{:x} tilemode=0x{:x} format=0x{:x} mip={} slice={}",
		(uint32)srcSurface->imagePtr, (uint32)srcSurface->mipPtr, (uint32)srcSurface->swizzle, (uint32)srcSurface->width, (uint32)srcSurface->height, (uint32)srcSurface->depth, (uint32)srcSurface->pitch,
		(uint32)srcSurface->tileMode.value(), (uint32)srcSurface->format.value(), srcMip, srcSlice);
	ecdLog_log(LogType::GX2, "dstSurface: imagePtr=0x{:08x} mipPtr=0x{:08x} swizzle=0x{:06x} width={} height={} depth={} pitch=0x{:x} tilemode=0x{:x} format=0x{:x} mip={} slice={}",
		(uint32)dstSurface->imagePtr, (uint32)dstSurface->mipPtr, (uint32)dstSurface->swizzle, (uint32)dstSurface->width, (uint32)dstSurface->height, (uint32)dstSurface->depth, (uint32)dstSurface->pitch,
		(uint32)dstSurface->tileMode.value(), (uint32)dstSurface->format.value(), dstMip, dstSlice);

	bool isGX2CPUCopy = srcSurface->tileMode == Latte::E_GX2TILEMODE::TM_LINEAR_SPECIAL || dstSurface->tileMode == Latte::E_GX2TILEMODE::TM_LINEAR_SPECIAL;
	if (isGX2CPUCopy)
	{
		LatteSurfaceCopyParam srcCopy{};
		srcCopy.physDataAddr = MEMPTR<void>(srcDataPtr).GetMPTR();
		srcCopy.swizzle = srcSurface->swizzle;
		srcCopy.surfaceFormat = srcSurface->format;
		srcCopy.heightInTexels = surfOutSrc.height;
		srcCopy.pitch = surfOutSrc.pitch;
		srcCopy.dim = srcSurface->dim;
		srcCopy.tilemode = srcTilemode;
		srcCopy.aa = srcSurface->aa;
		srcCopy.sliceIndex = (sint32)srcSlice;

		LatteSurfaceCopyParam dstCopy{};
		dstCopy.physDataAddr = MEMPTR<void>(dstDataPtr).GetMPTR();
		dstCopy.swizzle = dstSurface->swizzle;
		dstCopy.surfaceFormat = dstSurface->format;
		dstCopy.heightInTexels = surfOutDst.height;
		dstCopy.pitch = surfOutDst.pitch;
		dstCopy.dim = dstSurface->dim;
		dstCopy.tilemode = dstTilemode;
		dstCopy.aa = dstSurface->aa;
		dstCopy.sliceIndex = (sint32)dstSlice;

		LatteSurfaceCopyRect copyRect{};
		copyRect.x = 0;
		copyRect.y = 0;
		copyRect.width = copyWidth;
		copyRect.height = copyHeight;

		LatteAsyncCommand_queueTextureCopy(srcCopy, dstCopy, copyRect);
		// cpu copies have to be finished by the time GX2CopySurface returns
		// since we delegate the copy to the Latte thread, we have to wait for it to finish here
		LatteAsyncCommands_waitUntilAllProcessed();
		return;
	}

	// copy via GPU commands
	// for simplicity and performance ECD uses a HLE command to handle surface copies,
	// a more accurate implementation would setup actual drawcalls to copy the texture data
	GX2::GX2ReserveCmdSpace(23);
	gx2WriteGather_submit(pm4HeaderType3(IT_HLE_COPY_SURFACE_NEW, 4+9*2),
	// copy rect
	(uint32)0, // x
	(uint32)0, // y
	(uint32)copyWidth,
	(uint32)copyHeight,
	// src
	(uint32)MEMPTR<void>(srcDataPtr).GetMPTR(),
	(uint32)srcSurface->swizzle,
	(uint32)srcSurface->format.value(),
	(uint32)surfOutSrc.pitch,
	(uint32)surfOutSrc.height,
	srcSlice,
	(uint32)srcSurface->dim.value(),
	(uint32)srcTilemode,
	(uint32)srcSurface->aa,
	// dst
	(uint32)MEMPTR<void>(dstDataPtr).GetMPTR(),
	(uint32)dstSurface->swizzle,
	(uint32)dstSurface->format.value(),
	(uint32)surfOutDst.pitch,
	(uint32)surfOutDst.height,
	dstSlice,
	(uint32)dstSurface->dim.value(),
	(uint32)dstTilemode,
	(uint32)dstSurface->aa
	);
}

void gx2Surface_GX2CopySurface(GX2Surface* srcSurface, uint32 srcMip, uint32 srcSlice, GX2Surface* dstSurface, uint32 dstMip, uint32 dstSlice)
{
	GX2CopySurfaceInternal(srcSurface, srcMip, srcSlice, dstSurface, dstMip, dstSlice);
	// some titles (The Amazing Spider-Man) put the finished frame into the scan buffer with GX2CopySurface instead of
	// GX2CopyColorBufferToScanBuffer. Scan buffers are not emulated as memory, so present the source surface like the latter would
	uint32 scanTarget = (dstMip == 0) ? GX2::GX2GetScanTargetOfAddress(dstSurface->imagePtr) : 0;
	if (scanTarget != 0 && srcMip == 0)
	{
		GX2::GX2ReserveCmdSpace(10);
		gx2WriteGather_submitU32AsBE(pm4HeaderType3(IT_HLE_COPY_COLORBUFFER_TO_SCANBUFFER, 9));
		gx2WriteGather_submitU32AsBE(memory_virtualToPhysical(srcSurface->imagePtr));
		gx2WriteGather_submitU32AsBE((uint32)srcSurface->width);
		gx2WriteGather_submitU32AsBE((uint32)srcSurface->height);
		gx2WriteGather_submitU32AsBE((uint32)srcSurface->pitch);
		gx2WriteGather_submitU32AsBE((uint32)srcSurface->tileMode.value());
		gx2WriteGather_submitU32AsBE((uint32)srcSurface->swizzle);
		gx2WriteGather_submitU32AsBE(srcSlice);
		gx2WriteGather_submitU32AsBE((uint32)srcSurface->format.value());
		gx2WriteGather_submitU32AsBE(scanTarget);
	}
}

void gx2Export_GX2CopySurface(PPCInterpreter_t* hCPU)
{
	GX2Surface* srcSurface = (GX2Surface*)memory_getPointerFromVirtualOffset(hCPU->gpr[3]);
	uint32 srcMip = hCPU->gpr[4];
	uint32 srcSlice = hCPU->gpr[5];
	GX2Surface* dstSurface = (GX2Surface*)memory_getPointerFromVirtualOffset(hCPU->gpr[6]);
	uint32 dstMip = hCPU->gpr[7];
	uint32 dstSlice = hCPU->gpr[8];
	gx2Surface_GX2CopySurface(srcSurface, srcMip, srcSlice, dstSurface, dstMip, dstSlice);
	osLib_returnFromFunction(hCPU, 0);
}

typedef struct
{
	sint32 left;
	sint32 top;
	sint32 right;
	sint32 bottom;
}GX2Rect_t;

typedef struct  
{
	sint32 x;
	sint32 y;
}GX2Point_t;

void gx2Export_GX2CopySurfaceEx(PPCInterpreter_t* hCPU)
{
	ecdLog_logDebug(LogType::Force, "GX2CopySurfaceEx(0x{:08x},{},{},0x{:08x},{},{},{},0x{:08x},0x{:08x})", hCPU->gpr[3], hCPU->gpr[4], hCPU->gpr[5], hCPU->gpr[6], hCPU->gpr[7], hCPU->gpr[8], hCPU->gpr[9], hCPU->gpr[10], memory_readU32(hCPU->gpr[1]+0x8));
	GX2Surface* srcSurface = (GX2Surface*)memory_getPointerFromVirtualOffset(hCPU->gpr[3]);
	uint32 srcMip = hCPU->gpr[4];
	uint32 srcSlice = hCPU->gpr[5];
	GX2Surface* dstSurface = (GX2Surface*)memory_getPointerFromVirtualOffset(hCPU->gpr[6]);
	uint32 dstMip = hCPU->gpr[7];
	uint32 dstSlice = hCPU->gpr[8];
	sint32 rectCount = hCPU->gpr[9];
	MPTR rectSrcArrayMPTR = hCPU->gpr[10];
	MPTR pointDstArrayMPTR = memory_readU32(hCPU->gpr[1]+0x8);

	GX2Rect_t* rectSrc = (GX2Rect_t*)memory_getPointerFromVirtualOffset(rectSrcArrayMPTR);
	GX2Point_t* rectDst = (GX2Point_t*)memory_getPointerFromVirtualOffset(pointDstArrayMPTR);
	for (sint32 i = 0; i < rectCount; i++)
	{
		ecdLog_logDebug(LogType::Force, "rect left-top: {}/{} size: {}/{}", _swapEndianU32(rectSrc->left), _swapEndianU32(rectSrc->top), _swapEndianU32(rectSrc->right) - _swapEndianU32(rectSrc->left), _swapEndianU32(rectSrc->bottom) - _swapEndianU32(rectSrc->top));
	}

#ifdef ECD_DEBUG_ASSERT
	if( rectCount != 1 )
		assert_dbg();
	if( srcMip != 0 )
		assert_dbg();
	if( srcSlice != 0 )
		assert_dbg();
	if( dstMip != 0 )
		assert_dbg();
	if( dstSlice != 0 )
		assert_dbg();
#endif

	for(sint32 i=0; i<rectCount; i++)
	{
		uint32 srcWidth = srcSurface->width;
		uint32 srcHeight = srcSurface->height;
		// calculate rect size
		sint32 rectSrcX = (sint32)_swapEndianU32((uint32)rectSrc[i].left);
		sint32 rectSrcY = (sint32)_swapEndianU32((uint32)rectSrc[i].top);
		sint32 rectWidth = (sint32)_swapEndianU32((uint32)rectSrc[i].right) - rectSrcX;
		sint32 rectHeight = (sint32)_swapEndianU32((uint32)rectSrc[i].bottom) - rectSrcY;
		if( rectSrcX == 0 && rectSrcY == 0 && rectWidth == srcWidth && rectHeight == srcHeight )
		{
			// special case in which GX2CopySurfaceEx acts like GX2CopySurface()
			gx2Surface_GX2CopySurface(srcSurface, srcMip, srcSlice, dstSurface, dstMip, dstSlice);
		}
	}

	osLib_returnFromFunction(hCPU, 0);
}

void gx2Export_GX2ResolveAAColorBuffer(PPCInterpreter_t* hCPU)
{
	debug_printf("GX2ResolveAAColorBuffer(0x%08x,0x%08x,%d,%d)\n", hCPU->gpr[3], hCPU->gpr[4], hCPU->gpr[5], hCPU->gpr[6]);
	GX2ColorBuffer* srcColorBuffer = (GX2ColorBuffer*)memory_getPointerFromVirtualOffset(hCPU->gpr[3]);
	GX2Surface* srcSurface = &srcColorBuffer->surface;
	GX2Surface* dstSurface = (GX2Surface*)memory_getPointerFromVirtualOffset(hCPU->gpr[4]);
	uint32 srcMip = srcColorBuffer->viewMip;
	uint32 dstMip = hCPU->gpr[5];
	uint32 srcSlice = srcColorBuffer->viewFirstSlice;
	uint32 dstSlice = hCPU->gpr[6];

#ifdef ECD_DEBUG_ASSERT
	if( srcColorBuffer->viewMip != 0 || srcColorBuffer->viewFirstSlice != 0 )
		assert_dbg();
#endif

	// allocate pixel buffer
	sint32 dstWidth = dstSurface->width;
	sint32 dstHeight = dstSurface->height;
	sint32 srcWidth = srcSurface->width;
	sint32 srcHeight = srcSurface->height;

	uint32 dstMipWidth = std::max(dstWidth>>dstMip, 1);
	uint32 dstMipHeight = std::max(dstHeight>>dstMip, 1);
	uint32 srcMipWidth = std::max(srcWidth>>srcMip, 1);
	uint32 srcMipHeight = std::max(srcHeight>>srcMip, 1);

	// check if surface properties match
	if( srcSurface->width != dstSurface->width || srcSurface->height != dstSurface->height )
	{
		osLib_returnFromFunction(hCPU, 0);
		return;
	}
	if( dstMipWidth != srcMipWidth || dstMipHeight != srcMipHeight )
	{
		ecd_assert_suspicious();
		osLib_returnFromFunction(hCPU, 0);
		return;
	}
	// handle format
	Latte::E_GX2SURFFMT srcFormat = srcSurface->format;
	Latte::E_GX2SURFFMT dstFormat = dstSurface->format;
	sint32 srcStepX = 1;
	sint32 srcStepY = 1;
	sint32 dstStepX = 1;
	sint32 dstStepY = 1;
	auto srcHwFormat = Latte::GetHWFormat(srcFormat);
	auto dstHwFormat = Latte::GetHWFormat(dstFormat);
	// calculate step size for compressed textures
	if( Latte::IsCompressedFormat(srcHwFormat) )
	{
		srcStepX = 4;
		srcStepY = 4;
	}
	if(Latte::IsCompressedFormat(dstHwFormat) )
	{
		dstStepX = 4;
		dstStepY = 4;
	}
	ecd_assert_debug(srcStepX == dstStepX && srcStepY == dstStepY);

	if( srcHwFormat != dstHwFormat )
	{
		// mismatching format
		debug_printf("GX2ResolveAAColorBuffer(): Format mismatch\n");
		ecd_assert_unimplemented();
		osLib_returnFromFunction(hCPU, 0);
		return;
	}
	GX2CopySurfaceInternal(srcSurface, srcMip, srcSlice, dstSurface, dstMip, dstSlice);
	osLib_returnFromFunction(hCPU, 0);
}

void gx2Export_GX2ConvertDepthBufferToTextureSurface(PPCInterpreter_t* hCPU)
{
	ecdLog_log(LogType::GX2, "GX2ConvertDepthBufferToTextureSurface(0x{:x}, 0x{:x}, {}, {})", hCPU->gpr[3], hCPU->gpr[4], hCPU->gpr[5], hCPU->gpr[6]);
	GX2DepthBuffer* depthBuffer = (GX2DepthBuffer*)memory_getPointerFromVirtualOffset(hCPU->gpr[3]);
	GX2Surface* dstSurface = (GX2Surface*)memory_getPointerFromVirtualOffset(hCPU->gpr[4]);
	uint32 dstMip = hCPU->gpr[5];
	uint32 dstSlice = hCPU->gpr[6];

	if (dstMip != 0 || dstSlice != 0)
		debugBreakpoint();
	// get texture info
	LatteAddrLib::AddrSurfaceInfo_OUT surfOutSrc = { 0 };
	GX2::GX2CalculateSurfaceInfo(&depthBuffer->surface, 0, &surfOutSrc);
	LatteAddrLib::AddrSurfaceInfo_OUT surfOutDst = { 0 };
	GX2::GX2CalculateSurfaceInfo(dstSurface, 0, &surfOutDst);

	if (depthBuffer->surface.imagePtr == dstSurface->imagePtr)
	{
		// in-place re-tiling doesn't need any actual copy operation?
		if (dstMip != 0 || dstSlice != 0)
			debugBreakpoint();
		debug_printf("In-place re-tiling\n");
		osLib_returnFromFunction(hCPU, 0);
		return;
	}

	uint32 numSlices = std::max<uint32>(depthBuffer->viewNumSlices, 1);
	for (uint32 subSliceIndex = 0; subSliceIndex < numSlices; subSliceIndex++)
	{
		// send copy command to GPU
		GX2CopySurfaceInternal(&depthBuffer->surface, depthBuffer->viewMip.value(), depthBuffer->viewFirstSlice.value() + subSliceIndex, dstSurface, dstMip, dstSlice + subSliceIndex);
	}

	osLib_returnFromFunction(hCPU, 0);
}

namespace GX2
{
	void GX2SurfaceCopyInit()
	{
		osLib_addFunction("gx2", "GX2CopySurface", gx2Export_GX2CopySurface);
		osLib_addFunction("gx2", "GX2CopySurfaceEx", gx2Export_GX2CopySurfaceEx);
		osLib_addFunction("gx2", "GX2ResolveAAColorBuffer", gx2Export_GX2ResolveAAColorBuffer);
		osLib_addFunction("gx2", "GX2ConvertDepthBufferToTextureSurface", gx2Export_GX2ConvertDepthBufferToTextureSurface);
	}
};

