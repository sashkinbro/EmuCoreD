// SPDX-License-Identifier: GPL-3.0-or-later
// Closing a game is a list of steps; the log gets those that take long.
#pragma once
#include <chrono>

class EmuCoreD_Steps
{
public:
	template<typename Work>
	void operator()(const char* name, Work&& work)
	{
		const auto start = std::chrono::steady_clock::now();
		work();
		const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
		if (ms >= 50)
			ecdLog_log(LogType::Force, "Closing the game: {} took {} ms", name, ms);
	}
};
