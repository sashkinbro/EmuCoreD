#pragma once

struct LatteSurfaceCopyParam;
struct LatteSurfaceCopyRect;

void LatteAsyncCommands_queueForceTextureReadback(MPTR physAddr, MPTR mipAddr, uint32 swizzle, sint32 format, sint32 width, sint32 height, sint32 depth, uint32 pitch, uint32 slice, sint32 dim, Latte::E_HWTILEMODE tilemode, sint32 aa, sint32 level);
void LatteAsyncCommand_queueTextureCopy(const LatteSurfaceCopyParam& src, const LatteSurfaceCopyParam& dst, const LatteSurfaceCopyRect& rect);
void LatteAsyncCommands_queueDeleteShader(uint64 shaderBaseHash, uint64 shaderAuxHash, LatteConst::ShaderType shaderType);
void LatteAsyncCommands_waitUntilAllProcessed();

// one level of a texture as the game's processor wants to see it: rows of 'pitch' pixels, not tiled
struct LatteTextureReadRequest
{
	MPTR address;
	uint32 size; // of the whole level in memory
	Latte::E_GX2SURFFMT format;
	Latte::E_HWTILEMODE tileMode;
	uint32 swizzle, width, height, pitch, slice;
	uint8* output;
};
// Asks the GPU thread for what the host GPU drew there and waits for it. False: the memory of the game has the newest data
bool LatteAsyncCommands_readTexture(const LatteTextureReadRequest& request);

void LatteAsyncCommands_checkAndExecute();
