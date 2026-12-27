// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <glm/glm.hpp>

namespace emucored
{
	// How a GamePad is held that a stick turns, in the axes of one that lies on a table: x to the right, y out of its face,
	// z towards the player. Checked by the "touch" suite in core/wiiu/oracle.
	struct PadPose
	{
		static constexpr float kPi = 3.14159265f;

		float tilt; // 0 lies on a table, a quarter turn faces the player
		float wheel = 0.0f; // turned about the middle of its screen, clockwise. A quarter turn stands it on its side

		// "up" as the GamePad sees it
		glm::vec3 Up() const
		{
			const float s = std::sin(tilt);
			return {-s * std::sin(wheel), std::cos(tilt), -s * std::cos(wheel)};
		}
		// speed in radians in a second: to the right, up, clockwise. Returns the turn about the GamePad's own axes
		glm::vec3 Turn(glm::vec3 speed, float step)
		{
			const float tiltBefore = tilt, wheelBefore = wheel;
			const glm::vec3 across(std::cos(wheel), 0.0f, -std::sin(wheel)); // it nods about what is level in the room
			tilt = std::clamp(tilt + speed.y * step, 10.0f * kPi / 180.0f, 160.0f * kPi / 180.0f);
			wheel = std::clamp(wheel + speed.z * step, -kPi * 0.75f, kPi * 0.75f);
			return across * ((tilt - tiltBefore) / step) - glm::vec3(0.0f, (wheel - wheelBefore) / step, 0.0f) - Up() * speed.x;
		}
	};
} // namespace emucored
