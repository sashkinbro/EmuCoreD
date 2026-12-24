// SPDX-License-Identifier: GPL-3.0-or-later
// A game clears a picture and then draws on it. Done one by one, a phone's GPU writes the cleared picture to memory and
// reads it back for the draws. Here a clear waits: the render pass that draws on the picture starts with it, which costs
// nothing. Whatever else needs the picture first gets the clear the ordinary way.
#pragma once
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/CachedFBOVk.h"

struct EmuCoreDClearPass
{
	VKRObjectRenderPass* renderPass = nullptr; // null: nothing is cleared
	std::array<VkClearValue, 9> values{};
	uint32 count = 0;
	VkImageAspectFlags aspects = 0;
	uint8 colors = 0; // the color attachments that are cleared

	bool Covers(VkImageAspectFlags sampledAspects, uint8 sampledColors) const
	{
		return (sampledAspects & aspects & ~VK_IMAGE_ASPECT_COLOR_BIT) != 0 || (sampledColors & colors) != 0;
	}
};

// True: the clear waits, nothing is to be recorded now.
bool EmuCoreD_DeferColorClear(LatteTextureVk* texture, uint32 slice, uint32 mip, const VkClearColorValue& color);
bool EmuCoreD_DeferDepthClear(LatteTextureVk* texture, uint32 slice, uint32 mip, VkImageAspectFlags aspects, float depth, uint32 stencil);
// A render pass has ended for <reason>, or commands outside of one follow: records the waiting clears if they matter.
void EmuCoreD_FlushClears(PerfLog::RenderPassEnd reason);
// The texture is about to be cleared the ordinary way.
void EmuCoreD_FlushClearsOf(LatteTextureVk* texture);
// The texture is destroyed.
void EmuCoreD_ForgetClears(LatteTextureVk* texture);
// A shader of the coming draw samples a picture whose clear still waits.
bool EmuCoreD_SamplesWaitingClear(std::initializer_list<const VkDescriptorSetInfo*> sets);
// A render pass on <fbo> is about to begin: takes over the clears of its attachments.
EmuCoreDClearPass EmuCoreD_TakeClears(CachedFBOVk* fbo, VkCommandBuffer commands);
void EmuCoreD_ReleaseClearPasses();
