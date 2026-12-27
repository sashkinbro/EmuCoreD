// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

namespace oracle
{
	struct Settings
	{
		std::string suite = "all";
		std::string filter;       // one instruction, program kind or speed test
		uint32 count = 0;         // cases, 0 for the suite's own number
		uint64 seed = 1;
		uint32 examples = 2;      // differences printed in full
		bool anyDouble = false;
		bool estimates = false;
		bool startWithOverflow = false;
		bool exactNan = false;    // tell NaNs with different contents apart
	};
	int RunCpu(const Settings& settings);
	int RunCheats(const Settings& settings);
	int RunCopies(const Settings& settings);
	int RunThreads(const Settings& settings);
	int RunTextures(const Settings& settings);
	int RunTargets(const Settings& settings);
	int RunTouch(const Settings& settings);
	int RunFiles(const Settings& settings);
	int RunHidden(const Settings& settings);
	int RunWrites(const Settings& settings);
	int RunSaves(const Settings& settings);
	int RunGpu(const Settings& settings);
} // namespace oracle
