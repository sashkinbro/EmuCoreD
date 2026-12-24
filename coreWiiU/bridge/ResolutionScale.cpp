// SPDX-License-Identifier: GPL-3.0-or-later
#include "ResolutionScale.h"

#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Cafe/HW/Latte/Core/LatteTexture.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/LatteTextureViewVk.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/LatteTextureVk.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"

#include <bit>
#include <cmath>
#include <memory>

namespace
{
	double s_scale = 1.0;
	// The size of the twin that is being made (see TwinOf), 0: none is
	sint32 s_twinWidth = 0, s_twinHeight = 0;

	struct Twin
	{
		std::unique_ptr<LatteTextureVk> texture;
		std::vector<std::unique_ptr<LatteTextureViewVk>> views;
	};
	// never destroyed: at the end of the process the GPU is gone already
	auto& s_twins = *new std::unordered_map<LatteTexture*, Twin>;

	bool IsLinear(Latte::E_HWTILEMODE mode)
	{
		return mode == Latte::E_HWTILEMODE::TM_LINEAR_GENERAL || mode == Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED;
	}

	// A screen, whole or padded by the hardware to 8 or 32 lines, and its depth. Shadow maps and light maps have other
	// shapes. The picture for the GamePad stays as it is: it is small already.
	bool IsScreen(sint32 width, sint32 height)
	{
		static const sint32 s_minWidth = PerfLog::Tunable("resolution_min_width", 640);
		if (width < s_minWidth || height * 100 < width * 53 || height * 100 > width * 62)
			return false;
		return !(width >= 848 && width <= 864 && height >= 480 && height <= 512);
	}

	// The scale that this GPU can hold for a picture of this width. Pictures of one pass share the class of width, so
	// they always get the same one. A frame needs about sixteen such pictures: together a quarter of the memory.
	double ScaleFor(sint32 width)
	{
		static const auto s_limits = [] {
			const VkPhysicalDevice device = VulkanRenderer::GetInstance()->GetPhysicalDevice();
			VkPhysicalDeviceProperties properties{};
			vkGetPhysicalDeviceProperties(device, &properties);
			VkPhysicalDeviceMemoryProperties memory{};
			vkGetPhysicalDeviceMemoryProperties(device, &memory);
			VkDeviceSize largest = 0;
			for (uint32 i = 0; i < memory.memoryHeapCount; i++)
				largest = std::max(largest, memory.memoryHeaps[i].size);
			return std::pair<double, double>(properties.limits.maxImageDimension2D, (double)largest / (4 * 16 * 4));
		}();
		if (s_scale <= 1.0)
			return s_scale;
		const double widest = width <= 1280 ? 1280.0 : std::max(1920.0, (double)width);
		const double fits = std::min(s_limits.first / widest, std::sqrt(s_limits.second / (widest * widest * 9.0 / 16.0)));
		// quarters keep the sizes whole
		const double scale = std::max(1.0, std::min(s_scale, std::floor(fits * 4.0) / 4.0));
		static double s_told = 0.0;
		if (scale != s_scale && s_told != scale)
		{
			s_told = scale;
			cemuLog_log(LogType::Force, "Resolution: {}x is the most this device can hold for pictures {} wide", scale, width);
		}
		return scale;
	}

	// A picture of the same kind as <texture> in another size.
	Twin& TwinOf(LatteTexture* texture, sint32 width, sint32 height)
	{
		Twin& twin = s_twins[texture];
		if (twin.texture)
		{
			sint32 oldWidth, oldHeight;
			twin.texture->GetEffectiveSize(oldWidth, oldHeight, 0);
			if (oldWidth == width && oldHeight == height)
				return twin;
			twin.views.clear();
			twin.texture.reset();
		}
		s_twinWidth = width;
		s_twinHeight = height;
		twin.texture.reset(static_cast<LatteTextureVk*>(g_renderer->texture_createTextureEx(texture->dim, texture->physAddress, texture->physMipAddress,
			texture->format, texture->width, texture->height, texture->depth, texture->pitch, texture->mipLevels, texture->swizzle, texture->tileMode, texture->isDepth)));
		s_twinWidth = s_twinHeight = 0;
		twin.texture->isHostOnlyCopy = true;
		twin.texture->AllocateOnHost();
		twin.texture->isDataDefined = true;
		return twin;
	}

	bool CanStretch(VkFormat format)
	{
		static std::unordered_map<VkFormat, bool> s_known;
		const auto [entry, added] = s_known.try_emplace(format, false);
		if (added)
		{
			VkFormatProperties properties{};
			vkGetPhysicalDeviceFormatProperties(VulkanRenderer::GetInstance()->GetPhysicalDevice(), format, &properties);
			constexpr VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
			entry->second = (properties.optimalTilingFeatures & needed) == needed;
			if (!entry->second)
				cemuLog_log(LogType::Force, "Resolution: this GPU cannot stretch pictures of format {}", (sint32)format);
		}
		return entry->second;
	}

	// Both pictures have the same format.
	void Stretch(LatteTexture* src, sint32 srcMip, sint32 srcX, sint32 srcY, sint32 srcSlice, LatteTexture* dst, sint32 dstMip,
		sint32 dstX, sint32 dstY, sint32 dstSlice, sint32 width, sint32 height, sint32 slices)
	{
		sint32 fromWidth = width, fromHeight = height, toWidth = width, toHeight = height;
		LatteTexture_scaleToEffectiveSize(src, &fromWidth, &fromHeight, srcMip);
		LatteTexture_scaleToEffectiveSize(src, &srcX, &srcY, srcMip);
		LatteTexture_scaleToEffectiveSize(dst, &toWidth, &toHeight, dstMip);
		LatteTexture_scaleToEffectiveSize(dst, &dstX, &dstY, dstMip);
		if (fromWidth <= 0 || fromHeight <= 0 || toWidth <= 0 || toHeight <= 0)
			return;
		EmuCoreD_StretchNextCopy(toWidth, toHeight);
		g_renderer->texture_copyImageSubData(src, srcMip, srcX, srcY, srcSlice, dst, dstMip, dstX, dstY, dstSlice, fromWidth, fromHeight, slices);
		EmuCoreD_StretchNextCopy(0, 0);
	}
} // namespace

void emucored::SetResolutionScale(double scale)
{
	const int percent = PerfLog::Tunable("resolution_percent", 0);
	s_scale = percent > 0 ? percent / 100.0 : scale;
	if (!(s_scale >= 0.25 && s_scale <= 10.0))
		s_scale = 1.0;
	if (s_scale != 1.0)
		cemuLog_log(LogType::Force, "Resolution: {}x", s_scale);
}

void EmuCoreD_ChooseSize(LatteTexture& texture)
{
	auto& changed = texture.overwriteInfo;
	if (s_twinWidth)
	{
		changed.hasResolutionOverwrite = s_twinWidth != texture.width || s_twinHeight != texture.height;
		changed.width = s_twinWidth;
		changed.height = s_twinHeight;
		changed.depth = texture.depth;
		return;
	}
	if (s_scale == 1.0 || changed.hasResolutionOverwrite || changed.hasFormatOverwrite || texture.enableReadback)
		return;
	if ((texture.dim != Latte::E_DIM::DIM_2D && texture.dim != Latte::E_DIM::DIM_2D_ARRAY) || texture.IsCompressedFormat() ||
		IsLinear(texture.tileMode) || !IsScreen(texture.width, texture.height))
		return;
	const double scale = ScaleFor(texture.width);
	const sint32 width = std::max<sint32>(1, std::lround(texture.width * scale)), height = std::max<sint32>(1, std::lround(texture.height * scale));
	// a smaller picture has fewer mips
	if (texture.mipLevels > (sint32)std::bit_width((uint32)std::max(width, height)))
		return;
	changed.hasResolutionOverwrite = true;
	changed.width = width;
	changed.height = height;
	changed.depth = texture.depth;
}

const void* EmuCoreD_FitUpload(const LatteTexture& texture, sint32& width, sint32& height, const void* pixels, sint32 mip, uint32& size)
{
	if (texture.IsCompressedFormat() || width <= 0 || height <= 0 || size % (uint32)(width * height))
		return nullptr;
	const uint32 texel = size / (uint32)(width * height);
	sint32 newWidth, newHeight;
	texture.GetEffectiveSize(newWidth, newHeight, mip);
	static std::vector<uint8> s_fitted;
	s_fitted.resize((size_t)newWidth * newHeight * texel);
	const uint8* const from = static_cast<const uint8*>(pixels);
	const bool blend = texel == 4 && (texture.format == Latte::E_GX2SURFFMT::R8_G8_B8_A8_UNORM || texture.format == Latte::E_GX2SURFFMT::R8_G8_B8_A8_SRGB);
	for (sint32 y = 0; y < newHeight; y++)
	{
		uint8* to = s_fitted.data() + (size_t)y * newWidth * texel;
		// the middle of the new pixel, in 1/256 of an old one
		const sint32 centreY = std::clamp<sint32>((sint32)(((sint64)y * 2 + 1) * height * 128 / newHeight) - (blend ? 128 : 0), 0, (height - 1) * 256);
		const uint8* const row = from + (size_t)(centreY >> 8) * width * texel;
		const uint8* const nextRow = from + (size_t)std::min((centreY >> 8) + 1, height - 1) * width * texel;
		const uint32 down = centreY & 0xFF;
		for (sint32 x = 0; x < newWidth; x++, to += texel)
		{
			const sint32 centreX = std::clamp<sint32>((sint32)(((sint64)x * 2 + 1) * width * 128 / newWidth) - (blend ? 128 : 0), 0, (width - 1) * 256);
			const size_t left = (size_t)(centreX >> 8) * texel;
			if (!blend)
			{
				memcpy(to, row + left, texel);
				continue;
			}
			const size_t right = (size_t)std::min((centreX >> 8) + 1, width - 1) * texel;
			const uint32 across = centreX & 0xFF;
			for (uint32 c = 0; c < 4; c++)
			{
				const uint32 top = row[left + c] * (256 - across) + row[right + c] * across;
				const uint32 bottom = nextRow[left + c] * (256 - across) + nextRow[right + c] * across;
				to[c] = (uint8)((top * (256 - down) + bottom * down + 0x8000) >> 16);
			}
		}
	}
	width = newWidth;
	height = newHeight;
	size = (uint32)s_fitted.size();
	return s_fitted.data();
}

void EmuCoreD_CopyRescaled(LatteTexture* src, sint32 srcMip, sint32 srcX, sint32 srcY, sint32 srcSlice, LatteTexture* dst, sint32 dstMip,
	sint32 dstX, sint32 dstY, sint32 dstSlice, sint32 width, sint32 height, sint32 slices)
{
	if (g_renderer->GetType() != RendererAPI::Vulkan || src->IsCompressedFormat() || dst->IsCompressedFormat() || src->isDepth != dst->isDepth ||
		src->Is3DTexture() || dst->Is3DTexture())
		return;
	const VkFormat format = static_cast<LatteTextureVk*>(src)->GetImageObjUntracked()->m_format;
	if (!CanStretch(format))
		return;
	if (format == static_cast<LatteTextureVk*>(dst)->GetImageObjUntracked()->m_format)
	{
		Stretch(src, srcMip, srcX, srcY, srcSlice, dst, dstMip, dstX, dstY, dstSlice, width, height, slices);
		return;
	}
	// Another format means the same bits, not the same colours: change the size first, then copy the bits.
	double scaleX = 1.0, scaleY = 1.0;
	if (dst->overwriteInfo.hasResolutionOverwrite)
	{
		scaleX = (double)dst->overwriteInfo.width / dst->width;
		scaleY = (double)dst->overwriteInfo.height / dst->height;
	}
	LatteTexture* const twin = TwinOf(src, std::max<sint32>(1, std::lround(src->width * scaleX)), std::max<sint32>(1, std::lround(src->height * scaleY))).texture.get();
	Stretch(src, srcMip, srcX, srcY, srcSlice, twin, srcMip, srcX, srcY, srcSlice, width, height, slices);
	LatteTexture_scaleToEffectiveSize(twin, &srcX, &srcY, srcMip);
	sint32 copyWidth = width, copyHeight = height, maxWidth, maxHeight;
	LatteTexture_scaleToEffectiveSize(twin, &copyWidth, &copyHeight, srcMip);
	LatteTexture_scaleToEffectiveSize(dst, &dstX, &dstY, dstMip);
	dst->GetEffectiveSize(maxWidth, maxHeight, dstMip);
	copyWidth = std::min(copyWidth, maxWidth - dstX);
	copyHeight = std::min(copyHeight, maxHeight - dstY);
	if (copyWidth > 0 && copyHeight > 0)
		g_renderer->texture_copyImageSubData(twin, srcMip, srcX, srcY, srcSlice, dst, dstMip, dstX, dstY, dstSlice, copyWidth, copyHeight, slices);
}

LatteTextureView* EmuCoreD_OriginalSize(LatteTextureView* view)
{
	LatteTexture* const texture = view->baseTexture;
	if (!texture->overwriteInfo.hasResolutionOverwrite || texture->IsCompressedFormat() || texture->Is3DTexture() ||
		!CanStretch(static_cast<LatteTextureVk*>(texture)->GetImageObjUntracked()->m_format))
		return view;
	Twin& twin = TwinOf(texture, texture->width, texture->height);
	Stretch(texture, view->firstMip, 0, 0, view->firstSlice, twin.texture.get(), view->firstMip, 0, 0, view->firstSlice,
		texture->GetMipWidth(view->firstMip), texture->GetMipHeight(view->firstMip), 1);
	for (auto& known : twin.views)
		if (known->format == view->format && known->firstMip == view->firstMip && known->firstSlice == view->firstSlice)
			return known.get();
	return twin.views.emplace_back(std::make_unique<LatteTextureViewVk>(VulkanRenderer::GetInstance()->GetLogicalDevice(), twin.texture.get(),
		Latte::E_DIM::DIM_2D, view->format, view->firstMip, 1, view->firstSlice, 1, false)).get();
}

void EmuCoreD_ForgetTwin(LatteTexture* texture)
{
	const auto found = s_twins.find(texture);
	if (found == s_twins.end())
		return;
	Twin twin = std::move(found->second);
	s_twins.erase(found);
	twin.views.clear();
}
