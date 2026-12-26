#pragma once

#include "Cafe/HW/Latte/Core/LatteTexture.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VKRBase.h"

class LatteTextureViewVk : public LatteTextureView
{
public:
	LatteTextureViewVk(VkDevice device, class LatteTextureVk* texture, Latte::E_DIM dim, Latte::E_GX2SURFFMT format, sint32 firstMip, sint32 mipCount, sint32 firstSlice, sint32 sliceCount, bool registerView = true);
	~LatteTextureViewVk();

	static constexpr uint32 LATTE_RGBA_SWIZZLE = 0x06880000;

	uint64 GetUniqueId() const { return m_uniqueId; };
	VKRObjectTextureView* GetIdentityView(); // for attachments
	VKRObjectTextureView* GetSamplerView(uint32 gpuSamplerSwizzle);
	VkSampler GetDefaultTextureSampler(bool useLinearTexFilter);
	VkFormat GetFormat() const { return m_format; }

	LatteTextureVk* GetBaseImage() const { return (LatteTextureVk*)baseTexture; }
	
	// a view that many sets share (a shadow map, an empty texture) is in thousands of them, so no search when one is added
	void AddDescriptorSetReference(struct VkDescriptorSetInfo* dsInfo)
	{
		if (list_descriptorSets.empty() || list_descriptorSets.back() != dsInfo) // a set takes all its views before the next set begins
			list_descriptorSets.emplace_back(dsInfo);
	}
	void RemoveDescriptorSetReference(struct VkDescriptorSetInfo* dsInfo)
	{
		if (auto it = std::find(list_descriptorSets.begin(), list_descriptorSets.end(), dsInfo); it != list_descriptorSets.end())
		{
			*it = list_descriptorSets.back();
			list_descriptorSets.pop_back();
		}
	}

private:
	VkImageViewType GetImageViewTypeFromGX2Dim(Latte::E_DIM dim);
	VKRObjectTextureView* CreateView(VkComponentSwizzle r, VkComponentSwizzle g, VkComponentSwizzle b, VkComponentSwizzle a);

	// sampler views are created lazily and are cached by their GPU component swizzle mask
	// since a large majority of texture views will only have 1 or 2 instantiated image views, we use a small fixed-size cache
	// and only allocate the larger map (m_fallbackCache) if necessary
	inline static const uint32 CACHE_EMPTY_ENTRY = 0xFFFFFFFF;

	uint32 m_smallCacheSwizzle0 = { CACHE_EMPTY_ENTRY };
	uint32 m_smallCacheSwizzle1 = { CACHE_EMPTY_ENTRY };
	VKRObjectTextureView* m_smallCacheView0 = {};
	VKRObjectTextureView* m_smallCacheView1 = {};
	std::unordered_map<uint32, VKRObjectTextureView*>* m_fallbackCache{};
	VKRObjectTextureView* m_identityView{}; // attachment view when the default Latte RGBA sampler view is not a valid Vulkan identity view
	
	VkDevice m_device;
	VkFormat m_format;
	std::vector<struct VkDescriptorSetInfo*> list_descriptorSets; // list of descriptors sets referencing this view

	uint64 m_uniqueId;
};
