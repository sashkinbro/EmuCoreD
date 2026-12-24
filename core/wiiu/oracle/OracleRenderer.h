// SPDX-License-Identifier: GPL-3.0-or-later
// A renderer that draws nothing: the shader translator only asks it which rules to follow.
#pragma once
#include "Cafe/HW/Latte/Renderer/Renderer.h"

namespace oracle
{
	class RulesOnlyRenderer : public Renderer
	{
	public:
		RulesOnlyRenderer(bool nanRules, bool adreno) : Renderer(RendererAPI::Vulkan)
		{
			m_minMaxReturnsNaN = nanRules;
			m_relativeWriteSwitch = m_splitIntToFloat = adreno;
		}
		bool IsPadWindowActive() override { abort(); }
		void ClearColorbuffer(bool padView) override { abort(); }
		void DrawEmptyFrame(bool mainWindow) override { abort(); }
		void SwapBuffers(bool swapTV, bool swapDRC) override { abort(); }
		void DrawBackbufferQuad(LatteTextureView* texView, RendererOutputShader* shader, bool useLinearTexFilter, sint32 imageX, sint32 imageY, sint32 imageWidth, sint32 imageHeight, bool padView, bool clearBackground) override { abort(); }
		bool BeginFrame(bool mainWindow) override { abort(); }
		void Flush(bool waitIdle) override { abort(); }
		void NotifyLatteCommandProcessorIdle() override { abort(); }
		void ImguiEnd() override { abort(); }
		ImTextureID GenerateTexture(const std::vector<uint8>& data, const Vector2i& size) override { abort(); }
		void DeleteTexture(ImTextureID id) override { abort(); }
		void DeleteFontTextures() override { abort(); }
		void AppendOverlayDebugInfo() override { abort(); }
		void renderTarget_setViewport(float x, float y, float width, float height, float nearZ, float farZ, bool halfZ) override { abort(); }
		void renderTarget_setScissor(sint32 scissorX, sint32 scissorY, sint32 scissorWidth, sint32 scissorHeight) override { abort(); }
		LatteCachedFBO* rendertarget_createCachedFBO(uint64 key) override { abort(); }
		void rendertarget_deleteCachedFBO(LatteCachedFBO* fbo) override { abort(); }
		void rendertarget_bindFramebufferObject(LatteCachedFBO* cfbo) override { abort(); }
		void* texture_acquireTextureUploadBuffer(uint32 size) override { abort(); }
		void texture_releaseTextureUploadBuffer(uint8* mem) override { abort(); }
		TextureDecoder* texture_chooseDecodedFormat(Latte::E_GX2SURFFMT format, bool isDepth, Latte::E_DIM dim, uint32 width, uint32 height) override { abort(); }
		void texture_clearSlice(LatteTexture* hostTexture, sint32 sliceIndex, sint32 mipIndex) override { abort(); }
		void texture_loadSlice(LatteTexture* hostTexture, sint32 width, sint32 height, sint32 depth, void* pixelData, sint32 sliceIndex, sint32 mipIndex, uint32 compressedImageSize) override { abort(); }
		void texture_clearColorSlice(LatteTexture* hostTexture, sint32 sliceIndex, sint32 mipIndex, float r, float g, float b, float a) override { abort(); }
		void texture_clearDepthSlice(LatteTexture* hostTexture, uint32 sliceIndex, sint32 mipIndex, bool clearDepth, bool clearStencil, float depthValue, uint32 stencilValue) override { abort(); }
		LatteTexture* texture_createTextureEx(Latte::E_DIM dim, MPTR physAddress, MPTR physMipAddress, Latte::E_GX2SURFFMT format, uint32 width, uint32 height, uint32 depth, uint32 pitch, uint32 mipLevels, uint32 swizzle, Latte::E_HWTILEMODE tileMode, bool isDepth) override { abort(); }
		void texture_setLatteTexture(LatteTextureView* textureView, uint32 textureUnit) override { abort(); }
		void texture_copyImageSubData(LatteTexture* src, sint32 srcMip, sint32 effectiveSrcX, sint32 effectiveSrcY, sint32 srcSlice, LatteTexture* dst, sint32 dstMip, sint32 effectiveDstX, sint32 effectiveDstY, sint32 dstSlice, sint32 effectiveCopyWidth, sint32 effectiveCopyHeight, sint32 srcDepth) override { abort(); }
		LatteTextureReadbackInfo* texture_createReadback(LatteTextureView* textureView) override { abort(); }
		void surfaceCopy_copySurfaceWithFormatConversion(LatteTexture* sourceTexture, sint32 srcMip, sint32 srcSlice, LatteTexture* destinationTexture, sint32 dstMip, sint32 dstSlice, sint32 width, sint32 height) override { abort(); }
		void bufferCache_init(const sint32 bufferSize) override { abort(); }
		void bufferCache_upload(uint8* buffer, sint32 size, uint32 bufferOffset) override { abort(); }
		void bufferCache_copy(uint32 srcOffset, uint32 dstOffset, uint32 size) override { abort(); }
		void bufferCache_copyStreamoutToMainBuffer(uint32 srcOffset, uint32 dstOffset, uint32 size) override { abort(); }
		void buffer_bindVertexBuffers(std::span<BindBufferParam> bindings) override { abort(); }
		void buffer_bindUniformBuffer(LatteConst::ShaderType shaderType, uint32 bufferIndex, uint32 offset, uint32 size) override { abort(); }
		RendererShader* shader_create(RendererShader::ShaderType type, uint64 baseHash, uint64 auxHash, const std::string& source, bool compileAsync, bool isGfxPackSource) override { abort(); }
		void streamout_setupXfbBuffer(uint32 bufferIndex, sint32 ringBufferOffset, uint32 rangeAddr, uint32 rangeSize) override { abort(); }
		void streamout_begin() override { abort(); }
		void streamout_rendererFinishDrawcall() override { abort(); }
		void draw_beginSequence() override { abort(); }
		void draw_execute(uint32 baseVertex, uint32 baseInstance, uint32 instanceCount, uint32 count, MPTR indexDataMPTR, Latte::LATTE_VGT_DMA_INDEX_TYPE::E_INDEX_TYPE indexType, const LatteDrawcallContext& drawcallContext) override { abort(); }
		void draw_endSequence() override { abort(); }
		IndexAllocation indexData_reserveIndexMemory(uint32 size) override { abort(); }
		void indexData_releaseIndexMemory(IndexAllocation& allocation) override { abort(); }
		void indexData_uploadIndexMemory(IndexAllocation& allocation) override { abort(); }
		LatteQueryObject* occlusionQuery_create() override { abort(); }
		void occlusionQuery_destroy(LatteQueryObject* queryObj) override { abort(); }
		void occlusionQuery_flush() override { abort(); }
		void occlusionQuery_updateState() override { abort(); }
	};
} // namespace oracle
