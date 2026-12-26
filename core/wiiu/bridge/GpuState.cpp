// SPDX-License-Identifier: GPL-3.0-or-later
// The part of a quick save that lies in the GPU: its registers and the pictures that were drawn there and never written
// to the game's memory. Everything else (textures, buffers, shaders) is made again from the memory. Runs on the GPU thread.
#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteBufferCache.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/LatteTextureVk.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"
#include "Cafe/HW/Latte/Core/LatteIndices.h"
#include "bridge/GpuState.h"
#include "bridge/StateStream.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Common/FileStream.h"
#include "config/ActiveSettings.h"

void LatteTexture_GatherTextureRelations(LatteTexture* texture);
void EmuCoreD_ShownPicturesState(StateStream& stream);
extern uint64 _textureUpdateEventCounter;

namespace
{
	struct Region
	{
		VkBufferImageCopy copy;
		VkDeviceSize size;
	};

	struct Block
	{
		uint32 width, height, bytes;
	};

	// how vkCmdCopyImageToBuffer lays out the format, null: not known here
	Block BlockOf(VkFormat format, VkImageAspectFlags aspect)
	{
		if (aspect == VK_IMAGE_ASPECT_STENCIL_BIT)
			return {1, 1, 1};
		if (aspect == VK_IMAGE_ASPECT_DEPTH_BIT)
			return {1, 1, format == VK_FORMAT_D16_UNORM || format == VK_FORMAT_D16_UNORM_S8_UINT ? 2u : 4u};
		switch (format)
		{
		case VK_FORMAT_R4G4_UNORM_PACK8:
			return {1, 1, 1};
		case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
		case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
		case VK_FORMAT_A2B10G10R10_SNORM_PACK32:
		case VK_FORMAT_A2B10G10R10_UINT_PACK32:
		case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
			return {1, 1, 4};
		case VK_FORMAT_BC1_RGB_UNORM_BLOCK ... VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
		case VK_FORMAT_BC4_UNORM_BLOCK:
		case VK_FORMAT_BC4_SNORM_BLOCK:
		case VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK ... VK_FORMAT_ETC2_R8G8B8A1_SRGB_BLOCK:
		case VK_FORMAT_EAC_R11_UNORM_BLOCK:
		case VK_FORMAT_EAC_R11_SNORM_BLOCK:
			return {4, 4, 8};
		case VK_FORMAT_BC2_UNORM_BLOCK ... VK_FORMAT_BC3_SRGB_BLOCK:
		case VK_FORMAT_BC5_UNORM_BLOCK:
		case VK_FORMAT_BC5_SNORM_BLOCK:
		case VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK:
		case VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK:
		case VK_FORMAT_EAC_R11G11_UNORM_BLOCK:
		case VK_FORMAT_EAC_R11G11_SNORM_BLOCK:
		case VK_FORMAT_ASTC_4x4_UNORM_BLOCK:
		case VK_FORMAT_ASTC_4x4_SRGB_BLOCK:
			return {4, 4, 16};
		case VK_FORMAT_R4G4B4A4_UNORM_PACK16 ... VK_FORMAT_A1R5G5B5_UNORM_PACK16:
			return {1, 1, 2};
		case VK_FORMAT_R8_UNORM ... VK_FORMAT_R8_SRGB:
			return {1, 1, 1};
		case VK_FORMAT_R8G8_UNORM ... VK_FORMAT_R8G8_SRGB:
		case VK_FORMAT_R16_UNORM ... VK_FORMAT_R16_SFLOAT:
			return {1, 1, 2};
		case VK_FORMAT_R8G8B8A8_UNORM ... VK_FORMAT_B8G8R8A8_SRGB:
		case VK_FORMAT_R16G16_UNORM ... VK_FORMAT_R16G16_SFLOAT:
		case VK_FORMAT_R32_UINT ... VK_FORMAT_R32_SFLOAT:
			return {1, 1, 4};
		case VK_FORMAT_R16G16B16A16_UNORM ... VK_FORMAT_R16G16B16A16_SFLOAT:
		case VK_FORMAT_R32G32_UINT ... VK_FORMAT_R32G32_SFLOAT:
			return {1, 1, 8};
		case VK_FORMAT_R32G32B32A32_UINT ... VK_FORMAT_R32G32B32A32_SFLOAT:
			return {1, 1, 16};
		default:
			return {};
		}
	}

	// every mip level (and part of a depth picture) of the texture, one behind the other
	std::vector<Region> RegionsOf(LatteTextureVk* texture, sint32 fullWidth, sint32 fullHeight, VkDeviceSize& size)
	{
		std::vector<Region> regions;
		size = 0;
		const VkImageAspectFlags aspects = texture->GetImageAspect();
		for (VkImageAspectFlags aspect : {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT})
		{
			if ((aspects & aspect) == 0)
				continue;
			const Block block = BlockOf(texture->GetFormat(), aspect);
			if (block.bytes == 0)
				return {};
			for (sint32 mip = 0; mip < texture->mipLevels; mip++)
			{
				const sint32 width = std::max(1, fullWidth >> mip), height = std::max(1, fullHeight >> mip);
				const uint32 depth = texture->overwriteInfo.hasResolutionOverwrite ? std::max(1, texture->overwriteInfo.depth) : texture->depth;
				const uint32 slices = texture->Is3DTexture() ? std::max(1u, depth >> mip) : depth;
				Region region{};
				region.copy.bufferOffset = size;
				region.copy.imageSubresource = {aspect, (uint32)mip, 0, texture->Is3DTexture() ? 1 : slices};
				region.copy.imageExtent = {(uint32)width, (uint32)height, texture->Is3DTexture() ? slices : 1};
				region.size = (VkDeviceSize)((width + block.width - 1) / block.width) * ((height + block.height - 1) / block.height) * block.bytes * slices;
				regions.push_back(region);
				size += (region.size + 15) & ~15ull;
			}
		}
		return regions;
	}

	// A buffer that the processor sees, for one picture at a time
	class PictureBuffer
	{
	public:
		~PictureBuffer() { Free(); }

		uint8* Get(VkDeviceSize size)
		{
			if (size <= m_size)
				return m_data;
			Free();
			auto* renderer = VulkanRenderer::GetInstance();
			const VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
			const VkMemoryPropertyFlags visible = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
			if (!renderer->GetMemoryManager()->CreateBuffer(size, usage, visible | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, m_buffer, m_memory) &&
				!renderer->GetMemoryManager()->CreateBuffer(size, usage, visible, m_buffer, m_memory))
				return nullptr;
			void* data = nullptr;
			if (vkMapMemory(renderer->GetLogicalDevice(), m_memory, 0, VK_WHOLE_SIZE, 0, &data) != VK_SUCCESS)
				return nullptr;
			m_size = size;
			return m_data = (uint8*)data;
		}
		VkBuffer Buffer() const { return m_buffer; }

	private:
		void Free()
		{
			if (m_buffer != VK_NULL_HANDLE)
				VulkanRenderer::GetInstance()->GetMemoryManager()->DeleteBuffer(m_buffer, m_memory);
			m_buffer = VK_NULL_HANDLE;
			m_memory = VK_NULL_HANDLE;
			m_size = 0;
			m_data = nullptr;
		}

		VkBuffer m_buffer = VK_NULL_HANDLE;
		VkDeviceMemory m_memory = VK_NULL_HANDLE;
		VkDeviceSize m_size = 0;
		uint8* m_data = nullptr;
	};

	// The pictures of a game that is drawn at ten times its resolution would fill the storage: they are kept at twice the
	// console's own size and scaled up again
	void SavedSize(LatteTextureVk* texture, sint32& width, sint32& height)
	{
		texture->GetEffectiveSize(width, height, 0);
		if (width > texture->width * 2 && height > texture->height * 2 && !texture->Is3DTexture() && VulkanRenderer::GetInstance()->EmuCoreD_CanScale(texture->GetFormat()))
		{
			width = texture->width * 2;
			height = texture->height * 2;
		}
	}

	void CopyPicture(LatteTextureVk* texture, const std::vector<Region>& regions, sint32 width, sint32 height, VkBuffer buffer, bool intoTexture)
	{
		std::vector<VkBufferImageCopy> copies;
		for (const Region& region : regions)
			copies.push_back(region.copy);
		VulkanRenderer::GetInstance()->EmuCoreD_CopyPicture(texture, copies, width, height, buffer, intoTexture);
	}

	struct Picture
	{
		LatteTextureDefinition texture;
		uint32 lastRenderTargetSwizzle, dataHash;
		uint8 lightHash, readback, defined;
		uint32 format; // of the host, 0: the pixels are not in the save
		sint32 width, height; // as they are in the save
		uint64 lastWrite, lastUpdate;
	};

	void PictureState(StateStream& stream, LatteTexture* texture, PictureBuffer& buffer)
	{
		Picture picture{};
		std::vector<Region> regions;
		VkDeviceSize size = 0;
		if (!stream.Loading())
		{
			std::memset((void*)&picture, 0, sizeof(picture));
			SavedSize((LatteTextureVk*)texture, picture.width, picture.height);
			regions = RegionsOf((LatteTextureVk*)texture, picture.width, picture.height, size);
			picture.texture = LatteTextureDefinition(texture);
			picture.lastRenderTargetSwizzle = texture->lastRenderTargetSwizzle;
			picture.dataHash = texture->texDataHash2;
			picture.lightHash = texture->useLightHash;
			picture.readback = texture->enableReadback;
			picture.defined = texture->isDataDefined;
			picture.format = regions.empty() ? 0 : (uint32)((LatteTextureVk*)texture)->GetFormat();
			picture.lastWrite = texture->lastWriteEventCounter;
			picture.lastUpdate = texture->lastUpdateEventCounter;
			if (regions.empty())
				ecdLog_log(LogType::Force, "Quick save: a picture of the format {} is left out", (uint32)((LatteTextureVk*)texture)->GetFormat());
		}
		stream.Value(picture);
		if (stream.Loading())
		{
			const LatteTextureDefinition& t = picture.texture;
			if (!stream.Ok() || t.width == 0 || t.width > 16384 || t.height == 0 || t.height > 16384 || t.depth == 0 || t.depth > 8192 || t.mipLevels == 0 || t.mipLevels > 15 ||
				picture.width < 1 || picture.width > 32768 || picture.height < 1 || picture.height > 32768)
				return stream.Fail("a picture is damaged");
			texture = LatteTexture_CreateTexture(t.dim, t.physAddress, t.physMipAddress, t.format, t.width, t.height, t.depth, t.pitch, t.mipLevels, t.swizzle, t.tileMode, t.isDepth)->baseTexture;
			texture->lastRenderTargetSwizzle = picture.lastRenderTargetSwizzle;
			texture->texDataHash2 = picture.dataHash;
			texture->useLightHash = picture.lightHash != 0;
			texture->enableReadback = picture.readback != 0;
			texture->isDataDefined = picture.defined != 0;
			texture->isUpdatedOnGPU = true;
			texture->lastDataUpdateFrameCounter = LatteGPUState.frameCounter;
			regions = RegionsOf((LatteTextureVk*)texture, picture.width, picture.height, size);
		}
		for (sint32 i = 0; i < texture->GetSliceMipArraySize(); i++)
			stream.Value(texture->sliceMipInfo[i].lastDynamicUpdate);

		uint64 bytes = size;
		stream.Value(bytes);
		if (picture.format == 0 || !stream.Ok())
			return;
		if (!stream.Loading())
		{
			const uint8* data = buffer.Get(size);
			if (!data)
				return stream.Fail("not enough memory for the pictures");
			CopyPicture((LatteTextureVk*)texture, regions, picture.width, picture.height, buffer.Buffer(), false);
			stream.Bytes((void*)data, size);
			return;
		}
		sint32 width, height;
		texture->GetEffectiveSize(width, height, 0);
		const VkFormat format = ((LatteTextureVk*)texture)->GetFormat();
		const bool sameSize = width == picture.width && height == picture.height;
		const bool fits = bytes == size && picture.format == (uint32)format && (sameSize || VulkanRenderer::GetInstance()->EmuCoreD_CanScale(format));
		if (!fits) // the game draws most of them again with the next frame
			return stream.Skip(bytes);
		uint8* data = buffer.Get(size);
		if (!data)
			return stream.Fail("not enough memory for the pictures");
		stream.Bytes(data, size);
		if (stream.Ok())
			CopyPicture((LatteTextureVk*)texture, regions, picture.width, picture.height, buffer.Buffer(), true);
		texture->lastWriteEventCounter = picture.lastWrite;
		texture->lastUpdateEventCounter = picture.lastUpdate;
	}
}

bool VulkanRenderer::EmuCoreD_CanScale(VkFormat format) const
{
	VkFormatProperties properties{};
	vkGetPhysicalDeviceFormatProperties(m_physicalDevice, format, &properties);
	constexpr VkFormatFeatureFlags kBlit = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
	return (properties.optimalTilingFeatures & kBlit) == kBlit;
}

// The buffer holds the picture at width x height. If that is not the size of the texture, it goes through an image of
// that size
void VulkanRenderer::EmuCoreD_CopyPicture(LatteTextureVk* texture, const std::vector<VkBufferImageCopy>& copies, sint32 width, sint32 height, VkBuffer buffer, bool intoTexture)
{
	draw_endRenderPass(PerfLog::RenderPassEnd::Readback); // also records clears that still wait
	texture->GetImageObj()->flagForCurrentCommandBuffer();
	const VkCommandBuffer commands = getCurrentCommandBuffer();
	const VkImage image = texture->GetImageObj()->m_image;
	const VkImageLayout layout = intoTexture ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	const uint32 layers = texture->Is3DTexture() ? 1 : texture->depth;
	auto forEachLayer = [&](auto barrier) {
		for (sint32 mip = 0; mip < texture->mipLevels; mip++)
			for (uint32 slice = 0; slice < layers; slice++)
			{
				VkImageSubresourceLayers layer{texture->GetImageAspect(), (uint32)mip, slice, 1};
				barrier(layer);
			}
	};
	constexpr uint32 kAll = ANY_TRANSFER | IMAGE_READ | IMAGE_WRITE;

	sint32 fullWidth, fullHeight;
	texture->GetEffectiveSize(fullWidth, fullHeight, 0);
	VkImage scaled = VK_NULL_HANDLE;
	VkImageMemAllocation* scaledMemory = nullptr;
	VkImageSubresourceRange all{texture->GetImageAspect(), 0, (uint32)texture->mipLevels, 0, layers};
	if (width != fullWidth || height != fullHeight)
	{
		VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
		info.imageType = VK_IMAGE_TYPE_2D;
		info.format = texture->GetFormat();
		info.extent = {(uint32)width, (uint32)height, 1};
		// a small picture of a big texture may have fewer levels
		info.mipLevels = std::min<uint32>(texture->mipLevels, std::bit_width((uint32)std::max(width, height)));
		info.arrayLayers = layers;
		info.samples = VK_SAMPLE_COUNT_1_BIT;
		info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		if (vkCreateImage(m_logicalDevice, &info, nullptr, &scaled) != VK_SUCCESS)
			return;
		scaledMemory = memoryManager->imageMemoryAllocate(scaled);
		all.levelCount = info.mipLevels;
	}
	auto scale = [&](VkImage from, sint32 fromWidth, sint32 fromHeight, VkImage to, sint32 toWidth, sint32 toHeight) {
		VkFormatProperties properties{};
		vkGetPhysicalDeviceFormatProperties(m_physicalDevice, texture->GetFormat(), &properties);
		const bool linear = !texture->isDepth && (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
		for (uint32 mip = 0; mip < all.levelCount; mip++)
		{
			VkImageBlit blit{};
			blit.srcSubresource = blit.dstSubresource = {all.aspectMask, mip, 0, layers};
			blit.srcOffsets[1] = {std::max(1, fromWidth >> mip), std::max(1, fromHeight >> mip), 1};
			blit.dstOffsets[1] = {std::max(1, toWidth >> mip), std::max(1, toHeight >> mip), 1};
			vkCmdBlitImage(commands, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
		}
	};
	std::vector<VkBufferImageCopy> parts = copies;
	std::erase_if(parts, [&](const VkBufferImageCopy& part) { return part.imageSubresource.mipLevel >= all.levelCount; });

	forEachLayer([&](VkImageSubresourceLayers& layer) { barrier_image<kAll, ANY_TRANSFER>(texture, layer, layout); });
	if (scaled != VK_NULL_HANDLE)
		barrier_image<ANY_TRANSFER, ANY_TRANSFER>(scaled, all, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	if (intoTexture)
	{
		vkCmdCopyBufferToImage(commands, buffer, scaled ? scaled : image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32)parts.size(), parts.data());
		if (scaled != VK_NULL_HANDLE)
		{
			barrier_image<ANY_TRANSFER, ANY_TRANSFER>(scaled, all, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			scale(scaled, width, height, image, fullWidth, fullHeight);
		}
	}
	else
	{
		if (scaled != VK_NULL_HANDLE)
		{
			scale(image, fullWidth, fullHeight, scaled, width, height);
			barrier_image<ANY_TRANSFER, ANY_TRANSFER>(scaled, all, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		}
		vkCmdCopyImageToBuffer(commands, scaled ? scaled : image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, (uint32)parts.size(), parts.data());
	}
	forEachLayer([&](VkImageSubresourceLayers& layer) { barrier_image<ANY_TRANSFER, kAll>(texture, layer, texture->GetDefaultLayout()); });
	if (!intoTexture)
		barrier_bufferRange<TRANSFER_WRITE, HOST_READ>(buffer, 0, VK_WHOLE_SIZE);
	const uint64 commandBuffer = GetCurrentCommandBufferId();
	SubmitCommandBuffer();
	WaitCommandBufferFinished(commandBuffer);
	if (scaled != VK_NULL_HANDLE)
	{
		vkDestroyImage(m_logicalDevice, scaled, nullptr);
		memoryManager->imageMemoryFree(scaledMemory);
	}
}

void VulkanRenderer::EmuCoreD_FinishAll()
{
	draw_endRenderPass(PerfLog::RenderPassEnd::Readback);
	SubmitCommandBuffer();
	WaitDeviceIdle();
}

// Diagnostics: with log_textures in perf/tuning.txt and a file perf/dump_textures, every packed texture of the last frames is
// written to perf/tex/ as the GPU has it
void EmuCoreD_DumpTexturesOnRequest()
{
	static const bool s_on = PerfLog::Tunable("log_textures", 0) != 0;
	std::error_code error;
	if (!s_on || LatteGPUState.frameCounter % 60 != 0 || !fs::remove(ActiveSettings::GetUserDataPath("perf/dump_textures"), error))
		return;
	fs::create_directories(ActiveSettings::GetUserDataPath("perf/tex"), error);
	PictureBuffer buffer;
	uint32 count = 0;
	for (LatteTexture* texture : LatteTexture::GetAllTextures())
	{
		if (!texture || texture->isHostOnlyCopy || !texture->IsCompressedFormat() || LatteGPUState.frameCounter - texture->lastAccessFrameCount > 5)
			continue;
		sint32 width, height;
		texture->GetEffectiveSize(width, height, 0);
		VkDeviceSize size = 0;
		const auto regions = RegionsOf((LatteTextureVk*)texture, width, height, size);
		const uint8* data = regions.empty() ? nullptr : buffer.Get(size);
		if (!data)
			continue;
		CopyPicture((LatteTextureVk*)texture, regions, width, height, buffer.Buffer(), false);
		std::unique_ptr<FileStream> file(FileStream::createFile2(ActiveSettings::GetUserDataPath("perf/tex/{:08x}_{:08x}_{:04x}_{}x{}x{}_m{}_t{}_s{:x}_p{}_{}_v{}.bin", texture->physAddress, texture->physMipAddress, (uint32)texture->format,
			texture->width, texture->height, texture->depth, texture->mipLevels, (uint32)texture->tileMode, texture->swizzle, texture->pitch, texture->isUpdatedOnGPU ? "gpu" : "ram", (uint32)((LatteTextureVk*)texture)->GetFormat())));
		if (file)
			file->writeData(data, (sint32)size);
		count++;
	}
	ecdLog_log(LogType::Force, "Textures written: {}", count);
}

bool EmuCoreD_GpuCanBeSaved(std::string* why)
{
	if (LatteQuery_HasPendingGX2Queries())
	{
		*why = "an occlusion query";
		return false;
	}
	return true;
}

void EmuCoreD_GpuState(StateStream& stream)
{
	stream.Section("gpu");
	LatteTextureReadback_UpdateFinishedTransfers(true); // the game's memory gets what is on its way
	LatteStreamout_FlushReadbacks();
	LatteBufferCache_processDCFlushQueue();

	stream.Value(LatteGPUState.contextRegister);
	stream.Value(LatteGPUState.contextRegisterShadowAddr);
	stream.Value(LatteGPUState.contextControl0);
	stream.Value(LatteGPUState.contextControl1);
	uint64 flips = LatteGPUState.flipRequestCount;
	stream.Value(flips);
	LatteGPUState.flipRequestCount = flips;
	stream.Value(LatteGPUState.sharedAreaAddr);
	stream.Value(LatteGPUState.gx2InitCalled);
	stream.Value(LatteGPUState.tvBufferUsesSRGB);
	stream.Value(LatteGPUState.drcBufferUsesSRGB);
	stream.Value(LatteGPUState.tvGamma);
	stream.Value(LatteGPUState.drcGamma);
	for (auto& screen : LatteGPUState.osScreen.screen)
	{
		uint32 requested = screen.flipRequestCount, executed = screen.flipExecuteCount;
		stream.Value(screen.isEnabled);
		stream.Value(screen.physPtr);
		stream.Value(requested);
		stream.Value(executed);
		screen.flipRequestCount = requested;
		screen.flipExecuteCount = executed;
	}
	EmuCoreD_ShownPicturesState(stream);
	if (!stream.Ok())
		return;

	std::vector<LatteTexture*> pictures;
	if (stream.Loading())
	{
		LatteGPUState.sharedArea = LatteGPUState.sharedAreaAddr == MPTR_NULL ? nullptr : (gx2GPUSharedArea_t*)memory_getPointerFromVirtualOffset(LatteGPUState.sharedAreaAddr);
		VulkanRenderer::GetInstance()->EmuCoreD_FinishAll();
		LatteTC_UnloadAllTextures();
		LatteBufferCache_ForgetAll();
		LatteIndices_invalidateAll();
		LatteSHRC_ForgetShaderStates();
	}
	else
	{
		for (LatteTexture* texture : LatteTexture::GetAllTextures())
			if (texture && !texture->isHostOnlyCopy && texture->isUpdatedOnGPU)
				pictures.push_back(texture);
		// in the order in which they were drawn
		std::sort(pictures.begin(), pictures.end(), [](auto* a, auto* b) { return a->lastWriteEventCounter < b->lastWriteEventCounter; });
	}
	uint32 count = (uint32)pictures.size();
	uint64 events = _textureUpdateEventCounter;
	stream.Value(count);
	stream.Value(events);
	PictureBuffer buffer;
	for (uint32 i = 0; i < count && stream.Ok(); i++)
	{
		PictureState(stream, stream.Loading() ? nullptr : pictures[i], buffer);
		if (stream.Loading())
			_textureUpdateEventCounter = events; // making the textures counted too
	}
	if (!stream.Loading())
		return;
	for (LatteTexture* texture : LatteTexture::GetAllTextures())
		if (texture && !texture->isHostOnlyCopy)
			LatteTexture_GatherTextureRelations(texture);
	VulkanRenderer::GetInstance()->EmuCoreD_FinishAll();
}
