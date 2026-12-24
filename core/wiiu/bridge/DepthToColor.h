// SPDX-License-Identifier: GPL-3.0-or-later
// Games clear a colour buffer quickly by drawing depth into its memory. The picture then goes from the depth copy to
// the colour copy, and what the colour buffer holds is the bits of the depth value, not the value in its red channel.
#pragma once
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"

// True: the 32 bits of the depth value are a packed R11G11B10 colour.
inline bool EmuCoreD_IsPackedColorFromDepth(const LatteTexture* source, const LatteTexture* destination)
{
	return source->isDepth && !destination->isDepth && source->format == Latte::E_GX2SURFFMT::D32_FLOAT &&
		destination->format == Latte::E_GX2SURFFMT::R11_G11_B10_FLOAT;
}

// The shader that unpacks such a colour. An 11 bit float is a half float without its sign and its four lowest bits, a
// 10 bit one lacks five.
inline const char* EmuCoreD_PackedColorFromDepthShader()
{
	return "#version 450\r\n"
		"layout(location = 0) in flat ivec2 passSrcTexelOffset;\r\n"
		"layout(binding = 0) uniform sampler2D textureSrc;\r\n"
		"layout(location = 0) out vec4 colorOut0;\r\n"
		"in vec4 gl_FragCoord;\r\n"
		"\r\n"
		"void main(){\r\n"
		"uint bits = floatBitsToUint(texelFetch(textureSrc, passSrcTexelOffset + ivec2(gl_FragCoord.xy), 0).r);\r\n"
		"colorOut0 = vec4(unpackHalf2x16((bits & 0x7FFu) << 4).x, unpackHalf2x16(((bits >> 11) & 0x7FFu) << 4).x,\r\n"
		"\tunpackHalf2x16((bits >> 22) << 5).x, 1.0);\r\n"
		"}\r\n";
}
