// SPDX-License-Identifier: GPL-3.0-or-later
#include "FastCore.h"
#include "helpers.h"
#include "PerformanceHint.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include <sched.h>
#include <bit>

namespace FastCore
{
	static constexpr uint64 kSecond = 1000000000ull;
	static constexpr uint64 kVsyncNs = 16683333ull;
	static constexpr uint64 kSettle = kSecond / 2;		// after a move: the clock and the caches need a moment
	static constexpr uint64 kFirstPause = 8 * kSecond;	// after a try that did not help
	static constexpr uint64 kLongestPause = 128 * kSecond;
	static constexpr uint64 kStayAtLeast = 60 * kSecond;

	enum class Stage { Off, Normal, Trying, Fast, TryingNormal };

	static Stage s_stage = Stage::Off;
	static uint64 s_normalMask;
	static uint64 s_fastMask;
	static uint64 s_lastFrame;
	static uint64 s_ignoreUntil;
	static uint64 s_nextTry;
	static uint64 s_pause = kFirstPause;
	static uint64 s_stay = kStayAtLeast;
	static uint64 s_before; // time per frame before the move
	static uint64 s_time;
	static uint32 s_frames;

	static void Restart(uint64 now, uint64 settle)
	{
		s_time = s_frames = 0;
		s_ignoreUntil = now + settle;
	}

	static void Move(Stage stage, uint64 now)
	{
		const bool wasFast = s_stage == Stage::Trying || s_stage == Stage::Fast;
		const bool fast = stage == Stage::Trying || stage == Stage::Fast;
		s_stage = stage;
		if (wasFast != fast)
			PinCurrentThreadToCpuMask(fast ? s_fastMask : s_normalMask);
		Restart(now, wasFast != fast ? kSettle : 0);
	}

	void Start(unsigned long long normalMask, bool allowed)
	{
		s_stage = Stage::Off;
		if (!allowed || PerfLog::Tunable("fast_render", 1) == 0)
			return;
		s_fastMask = GetSpareFastestCpuMask();
		if (s_fastMask == 0)
			return;
		if (normalMask == 0)
		{
			cpu_set_t set;
			CPU_ZERO(&set);
			if (sched_getaffinity(0, sizeof(set), &set) != 0)
				return;
			for (int cpu = 0; cpu < 64; cpu++)
				if (CPU_ISSET(cpu, &set))
					normalMask |= 1ull << cpu;
		}
		s_normalMask = normalMask;
		s_lastFrame = s_nextTry = 0;
		s_pause = kFirstPause;
		s_stay = kStayAtLeast;
		s_stage = Stage::Normal;
		if (PerfLog::Tunable("fast_render", 1) == 2) // diagnostics: always there
		{
			PinCurrentThreadToCpuMask(s_fastMask);
			s_stage = Stage::Off;
		}
		ecdLog_log(LogType::Force, "LatteThread: may move to CPU mask {:#x} when the game is late", s_fastMask);
	}

	void FramePresented(unsigned int swapInterval)
	{
		if (s_stage == Stage::Off)
			return;
		const uint64 now = PerfHint::NowNs();
		const uint64 interval = s_lastFrame ? now - s_lastFrame : 0;
		s_lastFrame = now;
		// a pause, a loading screen: nothing to learn from it
		if (interval == 0 || interval > kSecond / 4)
		{
			Restart(now, kSettle);
			return;
		}
		if (now < s_ignoreUntil)
			return;
		s_time += interval;
		s_frames++;
		if (s_time < 2 * kSecond)
			return;
		const uint64 perFrame = s_time / s_frames;
		const uint64 wanted = std::clamp<uint64>(swapInterval, 1, 4) * kVsyncNs;
		const bool late = perFrame * 100 > wanted * 105;
		Restart(now, 0);

		switch (s_stage)
		{
		case Stage::Normal:
			if (late && now >= s_nextTry)
			{
				s_before = perFrame;
				Move(Stage::Trying, now);
			}
			break;
		case Stage::Trying:
			if (perFrame * 100 <= s_before * 95)
			{
				ecdLog_log(LogType::Force, "LatteThread: on a fast CPU, a frame takes {:.1f} ms instead of {:.1f}", perFrame / 1e6, s_before / 1e6);
				s_pause = kFirstPause;
				s_nextTry = now + s_stay;
				Move(Stage::Fast, now);
				break;
			}
			// some games hold 30 frames themselves, others wait for the GPU: ask less and less often
			s_nextTry = now + s_pause;
			s_pause = std::min(s_pause * 2, kLongestPause);
			Move(Stage::Normal, now);
			break;
		case Stage::Fast:
			// in time now: see once in a while whether the game would be without it, a calmer place needs less
			if (!late && now >= s_nextTry)
				Move(Stage::TryingNormal, now);
			break;
		case Stage::TryingNormal:
			if (late)
			{
				s_stay = std::min(s_stay * 2, 8 * kStayAtLeast);
				s_nextTry = now + s_stay;
				Move(Stage::Fast, now);
				break;
			}
			s_stay = kStayAtLeast;
			s_nextTry = 0;
			Move(Stage::Normal, now);
			break;
		default:
			break;
		}
	}
}
