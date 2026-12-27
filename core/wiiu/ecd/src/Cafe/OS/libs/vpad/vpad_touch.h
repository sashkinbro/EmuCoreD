// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The touch panel of the GamePad gives raw values of 12 bits, from bottom to top. A game turns them into pixels with the
// calibration, which it may read and set.
struct VPADTPCalibrationParam
{
	uint16be offsetX;
	uint16be offsetY;
	float32be scaleX; // to a screen of 1280x720
	float32be scaleY;
};

namespace vpad
{
	constexpr float kTouchRawWidth = 3883.0f, kTouchRawHeight = 3694.0f, kTouchRawMax = 4095.0f;
	constexpr uint16 kTouchOffsetX = 92, kTouchOffsetY = 254;

	inline VPADTPCalibrationParam DefaultTouchCalibration()
	{
		return {kTouchOffsetX, kTouchOffsetY, 1280.0f / kTouchRawWidth, 720.0f / kTouchRawHeight};
	}

	// x and y from 0 to 1, from the top left corner
	inline void TouchToRaw(float x, float y, uint16& rawX, uint16& rawY)
	{
		rawX = (uint16)(x * kTouchRawWidth + kTouchOffsetX);
		rawY = (uint16)(kTouchRawMax - y * kTouchRawHeight - kTouchOffsetY);
	}

	inline void RawToPixels(const VPADTPCalibrationParam& calibration, sint32 rawX, sint32 rawY, sint32 width, sint32 height, sint32& x, sint32& y)
	{
		const sint32 fromLeft = std::max(rawX - (sint32)(uint16)calibration.offsetX, 0);
		const sint32 fromTop = std::max((sint32)kTouchRawMax - rawY - (sint32)(uint16)calibration.offsetY, 0);
		x = (sint32)((double)fromLeft * (float)calibration.scaleX * width / 1280.0);
		y = (sint32)((double)fromTop * (float)calibration.scaleY * height / 720.0);
	}
} // namespace vpad
