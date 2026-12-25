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
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>

#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"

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

// Even frames. A game that draws every second or fourth refresh of the display is ready a little earlier or later each
// time, so a steady 30 fps came out as 25, 33 and 42 ms. Here each picture is asked for at an even time instead, late
// enough that all but one of thirty are ready for it. perf/tuning.txt even_frames=0: as soon as possible, as before.
// A game that draws every refresh gets one refresh after the other: Bayonetta 2 is ready after 10 to 24 ms, so of 60
// pictures a second five came together with the next one and were never seen.
namespace
{
	constexpr double kConsoleRefresh = 1e9 / 59.94;
	bool s_logEven = false;

	struct EvenFrames
	{
		VkSwapchainKHR swapchain = VK_NULL_HANDLE;
		uint32 id = 0;
		std::array<sint64, 16> asked{};   // by id: the refresh of the display that a picture was asked for
		std::array<sint64, 17> handed{};  // the last times a picture was handed over
		double even = 0;                  // the even time of the last picture
		uint32 lates = 0, shownLate = 0, evened = 0; // for the log
		double lead = 0;                  // how much later than it is handed over a picture is asked for
		sint64 last = 0;                  // the refresh the last picture was asked for, if the game draws every refresh
		uint32 raised = 0;                // the picture at which lead grew last
		double slack = 0;                 // the time pictures have until then, on average

		// The time from one picture to the next in console refreshes, 0 when the game has no steady speed.
		uint32 Cadence() const
		{
			if (handed[0] == 0)
				return 0;
			const double mean = (double)(handed.back() - handed.front()) / (double)(handed.size() - 1) / kConsoleRefresh;
			const double whole = std::round(mean);
			if (whole == 1 && last != 0 && mean < 1.13) // one or two are missing: EveryRefresh leaves a refresh out for them
				return 1;
			if (whole < 1 || whole > 4 || std::abs(mean - whole) > 0.06 * whole)
				return 0;
			for (size_t i = 1; i < handed.size(); i++) // one picture may be ready far later than the next, but none is missing
				if ((double)(handed[i] - handed[i - 1]) / kConsoleRefresh > whole * 1.85)
					return 0;
			return (uint32)whole;
		}

		void Learn(VkDevice device)
		{
			std::array<VkPastPresentationTimingGOOGLE, 16> past;
			uint32 count = (uint32)past.size();
			if (vkGetPastPresentationTimingGOOGLE(device, swapchain, &count, past.data()) < 0)
				return;
			const sint64 period = s_periodNs;
			for (uint32 i = 0; i < count && period > 0; i++)
			{
				const sint64 want = asked[past[i].presentID % asked.size()];
				if (past[i].desiredPresentTime == 0 || want == 0 || id - past[i].presentID >= asked.size())
					continue;
				const double late = (double)((sint64)past[i].actualPresentTime - want);
				lates++, shownLate += late > (double)period * 0.5;
				if (last != 0) // moving to another refresh is seen, so it should be rare; one disturbance counts once
				{
					const bool raise = late > (double)period * 0.5 && id - raised >= 12;
					if (raise)
						raised = id;
					lead = std::clamp(lead + (raise ? 3000000.0 : -5000.0), 0.0, 24e6);
				}
				else
					lead = std::clamp(lead + (late > (double)period * 0.5 ? 1200000.0 : -40000.0), 0.0, 24e6);
			}
		}

		// The next refresh. All pictures move to a later one when too many are not ready in time, and back when they all are.
		sint64 EveryRefresh(sint64 now, sint64 period, sint64 refresh)
		{
			const double time = last != 0 ? (double)(last + period - refresh) : (double)(now - refresh) + lead + (double)period * 0.5;
			sint64 at = refresh + (sint64)std::round(time / (double)period) * period;
			while (at <= now) // the game left a picture out
				at += period;
			slack = last != 0 ? slack + ((double)(at - now) - slack) / 24 : (double)(at - now);
			if (slack < lead)
				at += period, slack += (double)period;
			else if (slack > lead + 1.3 * (double)period)
				at -= period, slack -= (double)period;
			return last = at;
		}

		uint64 Next(VkDevice device, VkSwapchainKHR chain)
		{
			const sint64 now = NowNs(), period = s_periodNs, refresh = s_refreshNs;
			if (chain != swapchain)
				*this = {.swapchain = chain, .id = id, .lead = lead, .raised = id};
			id++;
			asked[id % asked.size()] = 0;
			std::move(handed.begin() + 1, handed.end(), handed.begin());
			handed.back() = now;
			Learn(device);
			const double step = Cadence() * kConsoleRefresh;
			if (s_logEven && id % 256 == 0)
			{
				ecdLog_log(LogType::Force, "Even frames: {} of 256 asked for, {} of {} shown late, asked {:.1f} ms later, display {:.2f} ms", evened, shownLate, lates, lead / 1e6, (double)period / 1e6);
				lates = shownLate = evened = 0;
			}
			if (step == 0 || period == 0 || std::abs(step - (double)period) > 0.01 * step && step < 1.6 * (double)period)
			{
				even = 0;
				last = 0;
				return 0;
			}
			if (step < 1.6 * (double)period)
			{
				even = 0;
				const sint64 at = EveryRefresh(now, period, refresh);
				asked[id % asked.size()] = at;
				evened++;
				return (uint64)(at - period / 2);
			}
			last = 0;
			const double ready = (double)now + lead;
			if (even == 0 || std::abs(ready - (even + step)) > 0.7 * step)
				even = ready;
			else
				even += step + (ready - (even + step)) / 24;
			// the refresh nearest to that time; asked for half a period early, so that clocks that differ do not miss it
			const sint64 at = refresh + (sint64)std::ceil((even - (double)refresh) / (double)period) * period;
			asked[id % asked.size()] = at;
			evened++;
			return (uint64)(at - period / 2);
		}
	};
	EvenFrames s_even;
	VkPresentTimeGOOGLE s_time;
	VkPresentTimesInfoGOOGLE s_times{VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE};
}

// Whether pictures are asked for ahead of time. One more of them then waits for the display.
bool EmuCoreD_EvenFrames()
{
	static const sint64 s_enabled = PerfLog::Tunable("even_frames", 1); // 2: also tells the log how it goes
	s_logEven = s_enabled == 2;
	return s_enabled && vkGetPastPresentationTimingGOOGLE;
}

// What to chain to VkPresentInfoKHR in front of <next> for the next picture of the game.
const void* EmuCoreD_EvenPresent(VkDevice device, VkSwapchainKHR swapchain, const void* next)
{
	if (!EmuCoreD_EvenFrames())
		return next;
	s_time.desiredPresentTime = s_even.Next(device, swapchain);
	s_time.presentID = s_even.id;
	s_times.pNext = next;
	s_times.swapchainCount = 1;
	s_times.pTimes = &s_time;
	return &s_times;
}
