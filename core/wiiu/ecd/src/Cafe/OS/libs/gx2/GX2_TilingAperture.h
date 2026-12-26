// Licence as GX2_TilingAperture.cpp: MPL-2.0.
#pragma once
#include "GX2_Surface.h"

namespace GX2
{
	struct TilingAperture
	{
		uint32 addr;
		uint32 size;
		uint32 endianMode;
		// surface info
		GX2Surface surface;
		uint32 mipLevel;
		uint32 sliceIndex;
	};

	// copies between the tiled surface and the linear picture of it that the game works with
	void GX2TilingAperture_RetileTextureAsync(TilingAperture* tilingAperture, bool doWrite);
}
