// SPDX-License-Identifier: GPL-3.0-or-later
// wiiu_oracle <all|ops|random|links|atomics|bench|cheats|copies|textures|targets|touch|files|hidden|writes|saves|threads|gpu|shaderops|shaders> [only=<name>] [count=<n>] [seed=<n>] [examples=<n>] [nan=exact] [doubles=any] [estimates=any] [so=any]
// The core's switches are read from perf/tuning.txt in the current folder.
#include "Oracle.h"

#include "config/ActiveSettings.h"

#include <cstdlib>
#include <cstring>

int main(int argc, char** argv)
{
	oracle::Settings settings;
	for (int i = 1; i < argc; i++)
	{
		const std::string_view arg = argv[i];
		const auto split = arg.find('=');
		if (split == std::string_view::npos)
		{
			settings.suite = arg;
			continue;
		}
		const auto key = arg.substr(0, split);
		const std::string value(arg.substr(split + 1));
		if (key == "only")
			settings.filter = value;
		else if (key == "count")
			settings.count = (uint32)strtoul(value.c_str(), nullptr, 0);
		else if (key == "seed")
			settings.seed = strtoull(value.c_str(), nullptr, 0);
		else if (key == "examples")
			settings.examples = (uint32)strtoul(value.c_str(), nullptr, 0);
		else if (key == "nan")
			settings.exactNan = value == "exact";
		else if (key == "doubles")
			settings.anyDouble = value == "any";
		else if (key == "estimates")
			settings.estimates = value == "any";
		else if (key == "so")
			settings.startWithOverflow = value == "any";
		else
		{
			printf("unknown argument %s\n", argv[i]);
			return 2;
		}
	}
	const fs::path here = fs::current_path();
	std::set<fs::path> failed;
	ActiveSettings::SetPaths(false, here / "oracle", here, here, here, here, failed);
	const bool gpu = settings.suite == "gpu" || settings.suite == "shaderops" || settings.suite == "shaders";
	const int result = settings.suite == "copies" ? oracle::RunCopies(settings) : settings.suite == "textures" ? oracle::RunTextures(settings) : settings.suite == "targets" ? oracle::RunTargets(settings) : settings.suite == "touch" ? oracle::RunTouch(settings) : settings.suite == "files" ? oracle::RunFiles(settings) : settings.suite == "hidden" ? oracle::RunHidden(settings) : settings.suite == "writes" ? oracle::RunWrites(settings) : settings.suite == "saves" ? oracle::RunSaves(settings) : settings.suite == "threads" ? oracle::RunThreads(settings) : settings.suite == "cheats" ? oracle::RunCheats(settings) : gpu ? oracle::RunGpu(settings) : oracle::RunCpu(settings);
	fflush(stdout);
	_exit(result); // the core's threads are not worth waiting for
}

// The bridge shows these to the user; here they go to the console.
void EmuCoreD_ShowCoreMessage(std::string_view message)
{
	printf("core: %.*s\n", (int)message.size(), message.data());
}
