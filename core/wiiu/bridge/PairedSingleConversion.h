// SPDX-License-Identifier: MPL-2.0
// Quantized loads and stores of the interpreter. The upstream tables are rounded to six digits (1/128 is 0.007813
// there) and zero from 2^-21 on, and a negative float went through an unsigned integer.
#pragma once
#include <algorithm>
#include <bit>
#include <cmath>

// scale: the six bits of the register, a signed power of two
inline float EmuCoreD_LoadScale(uint8 scale) { return std::ldexp(1.0f, -((sint32)(scale ^ 32) - 32)); }
inline float EmuCoreD_StoreScale(uint8 scale) { return std::ldexp(1.0f, (sint32)(scale ^ 32) - 32); }

inline float EmuCoreD_Dequantize(uint32 data, sint32 type, uint8 scale)
{
	switch (type)
	{
	case 4: return (float)(uint8)data * EmuCoreD_LoadScale(scale);
	case 5: return (float)(uint16)data * EmuCoreD_LoadScale(scale);
	case 6: return (float)(sint8)data * EmuCoreD_LoadScale(scale);
	case 7: return (float)(sint16)data * EmuCoreD_LoadScale(scale);
	default: return std::bit_cast<float>(data);
	}
}

inline uint32 EmuCoreD_Quantize(float data, sint32 type, uint8 scale)
{
	if (type < 4)
		return std::bit_cast<uint32>(data);
	const float low = type == 6 ? -128.0f : type == 7 ? -32768.0f : 0.0f;
	const float high = type == 4 ? 255.0f : type == 5 ? 65535.0f : type == 6 ? 127.0f : 32767.0f;
	const float scaled = data * EmuCoreD_StoreScale(scale);
	return std::isnan(scaled) ? 0 : (uint32)(sint32)std::clamp(scaled, low, high);
}
