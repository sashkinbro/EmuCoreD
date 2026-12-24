// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps the game's screen refresh in step with the real one. The console's 60 Hz come from a timer of the core, which
// runs a little faster than the display; so every few seconds the finished pictures came out right when the display
// takes the next one, and a steady game was shown for 16, 50, 16 ms. Here the timer takes the period of the display and
// moves slowly until pictures are handed over soon after a refresh, with most of the period left for the GPU.
#include "Common/precompiled.h"

#include <android/choreographer.h>
#include <android/looper.h>
#include <pthread.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

#include "Cafe/HW/Latte/Core/LattePerfLog.h"

namespace
{
	std::atomic<sint64> s_refreshNs{0}, s_periodNs{0}; // the last known refresh of the display and the time between two
	std::mutex s_mutex;
	double s_sin = 0, s_cos = 0; // running mean of the pictures' place within a period, as a direction

	sint64 NowNs()
	{
		timespec t;
		clock_gettime(CLOCK_MONOTONIC, &t); // the clock of the choreographer
		return t.tv_sec * 1000000000ll + t.tv_nsec;
	}

	struct Sampler
	{
		AChoreographer* choreographer;
		sint64 last = 0;
		sint64 shortest[4] = {INT64_MAX, INT64_MAX, INT64_MAX, INT64_MAX}; // a late callback misses refreshes
		uint32 count = 0;

		static void OnFrame(long frameTime, void* data)
		{
			auto& self = *static_cast<Sampler*>(data);
			if (self.last == 0)
			{
				self.last = frameTime;
				AChoreographer_postFrameCallback(self.choreographer, OnFrame, data);
				return;
			}
			self.shortest[self.count++ % 4] = frameTime - self.last;
			self.last = 0;
			const sint64 period = *std::min_element(self.shortest, self.shortest + 4);
			s_refreshNs = frameTime;
			s_periodNs = period > 3000000 && period < 50000000 ? period : 0;
			AChoreographer_postFrameCallbackDelayed(self.choreographer, OnFrame, data, 250);
		}
	};

	void* SamplerThread(void*)
	{
		pthread_setname_np(pthread_self(), "WiiU-Display");
		ALooper_prepare(0);
		Sampler sampler{AChoreographer_getInstance()};
		if (!sampler.choreographer)
			return nullptr;
		AChoreographer_postFrameCallback(sampler.choreographer, Sampler::OnFrame, &sampler);
		while (ALooper_pollOnce(-1, nullptr, nullptr, nullptr) != ALOOPER_POLL_ERROR) {}
		return nullptr;
	}

	// 0: off, otherwise the place in the period where pictures should come out, in percent
	sint64 Target()
	{
		static const sint64 s_target = [] {
			const sint64 target = std::clamp<sint64>(PerfLog::Tunable("display_phase", 25), 0, 99);
			pthread_t thread;
			if (target != 0 && pthread_create(&thread, nullptr, SamplerThread, nullptr) == 0)
				pthread_detach(thread);
			return target;
		}();
		return s_target;
	}
} // namespace

// A picture was handed to the display.
void EmuCoreD_NotePresent()
{
	const sint64 period = s_periodNs, refresh = s_refreshNs;
	if (period == 0)
		return;
	const double angle = 2 * M_PI * (double)((NowNs() - refresh) % period) / (double)period;
	std::lock_guard lock(s_mutex);
	s_sin += (std::sin(angle) - s_sin) / 16;
	s_cos += (std::cos(angle) - s_cos) / 16;
}

// The time until the next refresh of the console's screen; <nominal> when the display has no fitting rate.
uint64 EmuCoreD_RefreshPeriodNs(uint64 nominal)
{
	const sint64 target = Target(), period = s_periodNs;
	if (target == 0 || period == 0)
		return nominal;
	const double ratio = (double)nominal / (double)period, whole = std::round(ratio);
	if (whole < 1 || std::abs(ratio - whole) > 0.01 * whole)
		return nominal;
	double sine, cosine;
	{
		std::lock_guard lock(s_mutex);
		sine = s_sin, cosine = s_cos;
	}
	double off = 0;
	if (sine * sine + cosine * cosine > 0.05) // spread over the whole period: no place to speak of
		off = std::remainder((double)target / 100 - std::atan2(sine, cosine) / (2 * M_PI), 1.0) * (double)period;
	return (uint64)(whole * (double)period + std::clamp(off / 128, -60000.0, 60000.0));
}
