// SPDX-License-Identifier: GPL-3.0-or-later
// Runs a pixel shader once for each of kLanes pixels and hands back the 32 integers every pixel wrote.
#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace oracle
{
	constexpr uint32 kLanes = 64;
	constexpr uint32 kTargets = 8;
	using LaneOutput = std::array<uint32, kTargets * 4>;

	class GpuDevice
	{
	public:
		static std::unique_ptr<GpuDevice> Open(std::string& error);
		virtual ~GpuDevice() = default;
		virtual const std::string& Name() const = 0;
		// The uniform block is bound as set 1, <binding>. False when the driver or the compiler refuses the shader.
		virtual bool Run(const std::string& glsl, uint32 binding, const std::vector<uint32>& uniforms,
			std::array<LaneOutput, kLanes>& out, std::string& error) = 0;
	};
} // namespace oracle
