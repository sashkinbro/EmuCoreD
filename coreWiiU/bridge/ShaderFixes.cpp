// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShaderFixes.h"

#include "Cafe/HW/Latte/ISA/LatteReg.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"

#include <algorithm>
#include <cctype>

static bool s_zeroUnwrittenTargets = false;

void emucored::ChooseShaderFixes(uint64 titleId, std::string_view titleName)
{
	std::string name(titleName);
	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::toupper(c); });
	const bool needed = titleId == 0x0005000010128800ull ||
		(name.find("NEED FOR SPEED") != std::string::npos && name.find("MOST WANTED") != std::string::npos);
	s_zeroUnwrittenTargets = PerfLog::Tunable("zero_unwritten", needed ? 1 : 0) != 0;
}

uint32 EmuCoreD_UnwrittenTargets(const uint32* regs)
{
	if (!s_zeroUnwrittenTargets)
		return 0;
	const uint32 written = regs[mmCB_SHADER_MASK], enabled = regs[Latte::REGADDR::CB_TARGET_MASK];
	if ((written & 0xF) == 0 || (enabled & 0xF) == 0)
		return 0;
	uint32 targets = 0;
	for (uint32 i = 1; i < 8; i++)
	{
		const uint32 channels = 0xFu << (i * 4);
		if ((enabled & channels) && !(written & channels) && regs[mmCB_COLOR0_BASE + i] != 0 &&
			regs[mmCB_COLOR0_SIZE + i] == regs[mmCB_COLOR0_SIZE])
			targets |= 1u << i;
	}
	return targets;
}
