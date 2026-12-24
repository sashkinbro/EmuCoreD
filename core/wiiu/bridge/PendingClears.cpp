// SPDX-License-Identifier: GPL-3.0-or-later
// See PendingClears.h. All calls come from the core's graphics thread.
#include "PendingClears.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/LatteTextureViewVk.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/LatteTextureVk.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"

thread_local uint8 t_emucoredClearedColors = 0; // the color attachments the render pass made now starts by clearing

namespace
{
struct WaitingClear
{
	LatteTextureVk* texture;
	uint32 slice, mip;
	VkImageAspectFlags aspects;
	VkClearValue color, depthStencil;
};
std::vector<WaitingClear> s_waiting;

using PassKey = std::array<uint32, Latte::GPU_LIMITS::NUM_COLOR_ATTACHMENTS + 3>;
std::map<PassKey, VKRObjectRenderPass*> s_passes;

WaitingClear* Prepare(LatteTextureVk* texture, uint32 slice, uint32 mip)
{
	static const bool s_enabled = PerfLog::Tunable("fold_clears", 1) != 0;
	if (!s_enabled || texture->Is3DTexture() || texture->IsCompressedFormat())
		return nullptr;
	VkImageSubresourceRange range{texture->GetImageAspect(), mip, 1, slice, 1};
	if (texture->GetImageLayout(range) != texture->GetDefaultLayout())
		return nullptr;
	// also marks the texture as used: later uploads and copies must not be recorded ahead of the clear
	texture->GetImageObj()->flagForCurrentCommandBuffer();
	for (WaitingClear& clear : s_waiting)
		if (clear.texture == texture && clear.slice == slice && clear.mip == mip)
			return &clear;
	return &s_waiting.emplace_back(WaitingClear{texture, slice, mip});
}

void Record(const WaitingClear& clear)
{
	VulkanRenderer* renderer = VulkanRenderer::GetInstance();
	if (clear.aspects & VK_IMAGE_ASPECT_COLOR_BIT)
		renderer->ClearColorImage(clear.texture, clear.slice, clear.mip, clear.color.color, clear.texture->GetDefaultLayout());
	else
		renderer->ClearDepthImage(clear.texture, clear.slice, clear.mip, clear.aspects, clear.depthStencil.depthStencil.depth, clear.depthStencil.depthStencil.stencil);
}

template<typename Matches>
void RecordAll(const Matches& matches)
{
	std::vector<WaitingClear> now;
	std::erase_if(s_waiting, [&](const WaitingClear& clear) {
		if (!matches(clear))
			return false;
		now.push_back(clear);
		return true;
	});
	for (const WaitingClear& clear : now)
		Record(clear);
}

// The waiting clear of exactly the part of the texture that <view> draws on
WaitingClear* Find(LatteTextureView* view, const VkExtent2D& extent)
{
	if (!view)
		return nullptr;
	for (WaitingClear& clear : s_waiting)
	{
		if (clear.texture != view->baseTexture || (sint32)clear.slice != view->firstSlice || (sint32)clear.mip != view->firstMip || view->numSlice != 1)
			continue;
		sint32 width, height;
		clear.texture->GetEffectiveSize(width, height, clear.mip);
		const bool whole = (uint32)width == extent.width && (uint32)height == extent.height;
		return whole && static_cast<LatteTextureViewVk*>(view)->GetFormat() == clear.texture->GetFormat() ? &clear : nullptr;
	}
	return nullptr;
}
}

bool EmuCoreD_DeferColorClear(LatteTextureVk* texture, uint32 slice, uint32 mip, const VkClearColorValue& color)
{
	WaitingClear* clear = texture->isDepth ? nullptr : Prepare(texture, slice, mip);
	if (!clear)
		return false;
	clear->aspects = VK_IMAGE_ASPECT_COLOR_BIT;
	clear->color.color = color;
	return true;
}

bool EmuCoreD_DeferDepthClear(LatteTextureVk* texture, uint32 slice, uint32 mip, VkImageAspectFlags aspects, float depth, uint32 stencil)
{
	// a pass that starts by clearing depth has the same trouble as one that only clears, see m_clearDepthByPass
	if (aspects == 0 || !VulkanRenderer::GetInstance()->ClearsDepthByPass())
		return false;
	WaitingClear* clear = Prepare(texture, slice, mip);
	if (!clear)
		return false;
	clear->aspects |= aspects;
	if (aspects & VK_IMAGE_ASPECT_DEPTH_BIT)
		clear->depthStencil.depthStencil.depth = depth;
	if (aspects & VK_IMAGE_ASPECT_STENCIL_BIT)
		clear->depthStencil.depthStencil.stencil = stencil;
	return true;
}

void EmuCoreD_FlushClears(PerfLog::RenderPassEnd reason)
{
	using End = PerfLog::RenderPassEnd;
	if (s_waiting.empty() || reason == End::Clear || reason == End::Fbo || reason == End::SelfDependency || reason == End::BufferUpload || reason == End::BufferCopy || reason == End::Query)
		return;
	RecordAll([](const WaitingClear&) { return true; });
}

void EmuCoreD_FlushClearsOf(LatteTextureVk* texture)
{
	if (!s_waiting.empty())
		RecordAll([texture](const WaitingClear& clear) { return clear.texture == texture; });
}

void EmuCoreD_ForgetClears(LatteTextureVk* texture)
{
	std::erase_if(s_waiting, [texture](const WaitingClear& clear) { return clear.texture == texture; });
}

bool EmuCoreD_SamplesWaitingClear(std::initializer_list<const VkDescriptorSetInfo*> sets)
{
	if (s_waiting.empty())
		return false;
	for (const VkDescriptorSetInfo* set : sets)
		if (set)
			for (const LatteTextureVk* texture : set->list_fboCandidates)
				for (const WaitingClear& clear : s_waiting)
					if (clear.texture == texture)
						return true;
	return false;
}

EmuCoreDClearPass EmuCoreD_TakeClears(CachedFBOVk* fbo, VkCommandBuffer commands)
{
	EmuCoreDClearPass result;
	if (s_waiting.empty())
		return result;
	VKRObjectRenderPass::AttachmentInfo_t info{};
	PassKey key{};
	std::vector<const WaitingClear*> taken;
	uint32 count = 0;
	for (uint32 i = 0; i < Latte::GPU_LIMITS::NUM_COLOR_ATTACHMENTS; i++)
	{
		auto* view = static_cast<LatteTextureViewVk*>(fbo->colorBuffer[i].texture);
		if (!view)
			continue;
		info.colorAttachment[i].isPresent = true;
		info.colorAttachment[i].format = view->GetFormat();
		key[i] = (uint32)view->GetFormat();
		if (const WaitingClear* clear = Find(view, fbo->GetExtend()))
		{
			result.values[count] = clear->color;
			result.colors |= 1 << i;
			result.aspects |= VK_IMAGE_ASPECT_COLOR_BIT;
			taken.push_back(clear);
		}
		count++;
	}
	VkImageAspectFlags depthAspects = 0;
	if (auto* view = static_cast<LatteTextureViewVk*>(fbo->depthBuffer.texture))
	{
		info.depthAttachment.isPresent = true;
		info.depthAttachment.format = view->GetFormat();
		info.depthAttachment.hasStencil = view->baseTexture->hasStencil;
		key[Latte::GPU_LIMITS::NUM_COLOR_ATTACHMENTS] = (uint32)view->GetFormat();
		if (const WaitingClear* clear = Find(view, fbo->GetExtend()))
		{
			result.values[count] = clear->depthStencil;
			depthAspects = clear->aspects;
			result.aspects |= depthAspects;
			taken.push_back(clear);
		}
		count++;
	}
	if (!taken.empty())
	{
		key[Latte::GPU_LIMITS::NUM_COLOR_ATTACHMENTS + 1] = result.colors | (depthAspects << 8);
		key[Latte::GPU_LIMITS::NUM_COLOR_ATTACHMENTS + 2] = info.depthAttachment.hasStencil;
		VKRObjectRenderPass*& pass = s_passes[key];
		if (!pass)
		{
			t_emucoredClearedColors = result.colors;
			pass = new VKRObjectRenderPass(info, Latte::GPU_LIMITS::NUM_COLOR_ATTACHMENTS, false, depthAspects);
			t_emucoredClearedColors = 0;
		}
		result.renderPass = pass;
		result.count = count;
		std::erase_if(s_waiting, [&](const WaitingClear& clear) { return std::find(taken.begin(), taken.end(), &clear) != taken.end(); });
		// what was drawn with the old content has to be done before it is cleared
		VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
		barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		constexpr VkPipelineStageFlags kTargets = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		vkCmdPipelineBarrier(commands, kTargets | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, kTargets, 0, 1, &barrier, 0, nullptr, 0, nullptr);
	}
	// a clear of another part, or one this pass cannot start with
	auto& attached = fbo->GetTextures();
	RecordAll([&](const WaitingClear& clear) { return std::find(attached.begin(), attached.end(), static_cast<LatteTexture*>(clear.texture)) != attached.end(); });
	return result;
}

void EmuCoreD_ReleaseClearPasses()
{
	s_waiting.clear();
	for (auto& [key, pass] : s_passes)
		VulkanRenderer::GetInstance()->ReleaseDestructibleObject(pass);
	s_passes.clear();
}
