// SPDX-License-Identifier: GPL-3.0-or-later
// A touch on the GamePad goes through the raw values of the panel and through the game's calibration. It has to come out at
// the pixel where the finger is. A development tool for the device's shell, never part of the app.
#include "Oracle.h"

#include "Cafe/OS/libs/vpad/vpad_touch.h"
#include "bridge/WiiUPadPose.h"

#include <random>

namespace oracle
{
	int RunTouch(const Settings& settings)
	{
		std::mt19937_64 random(settings.seed);
		std::uniform_real_distribution<float> part(0.0f, 1.0f);
		const uint32 count = settings.count ? settings.count : 100000;
		constexpr sint32 kSizes[][2] = {{1920, 1080}, {1280, 720}, {854, 480}};
		uint32 wrong = 0;
		for (uint32 i = 0; i < count; i++)
		{
			const auto [width, height] = kSizes[i % 3];
			const float x = i == 0 ? 0.0f : i == 1 ? 1.0f : part(random), y = i == 0 ? 0.0f : i == 1 ? 1.0f : part(random);
			uint16 rawX, rawY;
			vpad::TouchToRaw(x, y, rawX, rawY);
			VPADTPCalibrationParam calibration = vpad::DefaultTouchCalibration();
			// a game moves the point: each value has an effect of its own
			const sint32 movedX = random() % 32, movedY = random() % 32;
			const float widerX = 1.0f + part(random) / 4, widerY = 1.0f + part(random) / 4;
			calibration.offsetX = (uint16)(calibration.offsetX + movedX);
			calibration.offsetY = (uint16)(calibration.offsetY + movedY);
			calibration.scaleX = calibration.scaleX * widerX;
			calibration.scaleY = calibration.scaleY * widerY;
			sint32 pixelX, pixelY;
			vpad::RawToPixels(calibration, rawX, rawY, width, height, pixelX, pixelY);
			const float wantedX = std::max(x * width - movedX * (width / vpad::kTouchRawWidth), 0.0f) * widerX;
			const float wantedY = std::max(y * height - movedY * (height / vpad::kTouchRawHeight), 0.0f) * widerY;
			if (std::abs(pixelX + 0.5f - wantedX) > 1.6f || std::abs(pixelY + 0.5f - wantedY) > 1.6f)
			{
				if (++wrong <= settings.examples)
					printf("touch at %.4f %.4f of %dx%d: %d %d instead of %.1f %.1f\n", x, y, width, height, pixelX, pixelY, wantedX, wantedY);
			}
		}
		// A GamePad turned by a stick: what stands still in the room moves the other way in the GamePad's own axes, so "up"
		// follows from the turns alone. Games compare the two and take the difference for a shaking hand.
		for (uint32 i = 0; i < 300; i++)
		{
			emucored::PadPose pose{70.0f * emucored::PadPose::kPi / 180.0f};
			glm::dvec3 up = pose.Up();
			for (uint32 change = 0; change < 5; change++)
			{
				const glm::vec3 speed(part(random) * 4 - 2, part(random) * 4 - 2, part(random) * 4 - 2);
				for (uint32 k = 0; k < 4000; k++)
				{
					const glm::dvec3 turn = pose.Turn(speed, 0.0001f);
					up = glm::normalize(up - glm::cross(turn, up) * 0.0001);
				}
			}
			if (glm::distance(up, glm::dvec3(pose.Up())) > 0.01 || std::abs(pose.wheel) > emucored::PadPose::kPi)
			{
				if (++wrong <= settings.examples)
					printf("turned GamePad: up is %.3f away\n", glm::distance(up, glm::dvec3(pose.Up())));
			}
		}
		emucored::PadPose side{emucored::PadPose::kPi / 2};
		side.Turn({0, 0, -emucored::PadPose::kPi / 2}, 1.0f); // like a wheel to the left: the right side comes up
		if (side.Up().x < 0.999f)
			wrong++, printf("a GamePad turned to the left does not stand on its left side\n");
		printf("touch: %u of %u differ\n", wrong, count);
		return wrong != 0;
	}
} // namespace oracle
