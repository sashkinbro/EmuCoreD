#include "Cafe/HW/Espresso/Const.h"
#include "config/ActiveSettings.h"
#include "Cafe/HW/Espresso/PPCState.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "bridge/StateStream.h"
#include <unordered_map>
#include <dlfcn.h>

// The guest's clock, in cycles of its processor: a linear function of the host's counter. Every core reads it all the time
// (games spin on it), so reading takes no lock. The function only changes when the speed does or the emulation is paused

static uint64 HostFrequency()
{
	uint64 frequency;
	asm volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
	return frequency;
}

static const uint64 _rdtscFrequency = HostFrequency();

struct GuestClock
{
	std::atomic<uint32> version{}; // odd while the fields change
	std::atomic<uint64> hostStart{};
	std::atomic<uint64> guestStart{};
	std::atomic<uint64> cyclesPerTick{}; // and the 64 bits behind the point
	std::atomic<uint64> cyclesPerTickFraction{};
	std::atomic<uint32> shift{};
};
static GuestClock s_clock;
static std::mutex s_clockMutex; // held by whoever changes it
static bool s_frozen = false; // guarded by s_clockMutex

static uint64 HostTicks()
{
	uint64 ticks;
	asm volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(ticks));
	return ticks;
}

static uint64 GuestCycles(uint64 hostTicks, uint64 hostStart, uint64 guestStart, uint64 cyclesPerTick, uint64 fraction)
{
	const uint64 passed = hostTicks > hostStart ? hostTicks - hostStart : 0;
	return guestStart + passed * cyclesPerTick + (uint64)(((unsigned __int128)passed * fraction) >> 64);
}

// s_clockMutex is held
static uint64 CurrentCycles(uint64 hostTicks)
{
	return GuestCycles(hostTicks, s_clock.hostStart, s_clock.guestStart, s_clock.cyclesPerTick, s_clock.cyclesPerTickFraction);
}

// s_clockMutex is held. The clock goes on from guestCycles
static void Restart(uint64 hostTicks, uint64 guestCycles)
{
	const uint32 shift = ActiveSettings::GetTimerShiftFactor(); // 3: normal speed
	const unsigned __int128 rate = s_frozen ? 0 : (((unsigned __int128)Espresso::CORE_CLOCK << 67) / _rdtscFrequency) >> shift;
	const uint32 version = s_clock.version.load(std::memory_order_relaxed);
	s_clock.version.store(version + 1, std::memory_order_relaxed);
	std::atomic_thread_fence(std::memory_order_release);
	s_clock.hostStart.store(hostTicks, std::memory_order_relaxed);
	s_clock.guestStart.store(guestCycles, std::memory_order_relaxed);
	s_clock.cyclesPerTick.store((uint64)(rate >> 64), std::memory_order_relaxed);
	s_clock.cyclesPerTickFraction.store((uint64)rate, std::memory_order_relaxed);
	s_clock.shift.store(shift, std::memory_order_relaxed);
	s_clock.version.store(version + 2, std::memory_order_release);
}

void PPCTimer_start()
{
	std::scoped_lock lock(s_clockMutex);
	Restart(HostTicks(), 0);
}

uint64 PPCTimer_getRawTsc()
{
	return __rdtsc();
}

uint64 PPCTimer_microsecondsToTsc(uint64 us)
{
	return (us * _rdtscFrequency) / 1000000ULL;
}

uint64 PPCTimer_tscToMicroseconds(uint64 ticks)
{
	return (uint64)((unsigned __int128)ticks * 1000000ULL / _rdtscFrequency);
}

// diagnostics (perf/tuning.txt timer_stats=1): how often the guest clock is read and from where. Each read of the host
// counter costs ~205 ns on the Retroid Pocket 5 (its kernel traps EL0 cntvct_el0 reads), ~17 ns elsewhere
struct TimerReadStats
{
	uint64 calls = 0;
	uint64 lastDump = 0;
	std::unordered_map<uint64, uint32> sites; // (host return address offset << 32) | guest LR
};
static TimerReadStats* s_timerStats = nullptr;

static void TimerStats_Record(void* hostRet, uint64 now)
{
	TimerReadStats& st = *s_timerStats;
	st.calls++;
	if ((st.calls & 31) == 0)
	{
		Dl_info info{};
		uint64 hostOff = (uint64)hostRet;
		if (dladdr(hostRet, &info) && info.dli_fbase)
			hostOff -= (uint64)info.dli_fbase;
		auto* cpu = PPCInterpreter_getCurrentInstance();
		uint32 guestLR = cpu ? cpu->spr.LR : 0;
		st.sites[(hostOff << 32) | guestLR]++;
	}
	if (st.lastDump == 0)
		st.lastDump = now;
	const uint64 elapsed = now - st.lastDump;
	if (_rdtscFrequency && elapsed >= _rdtscFrequency * 10)
	{
		const double secs = (double)elapsed / (double)_rdtscFrequency;
		std::vector<std::pair<uint64, uint32>> v(st.sites.begin(), st.sites.end());
		std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
		ecdLog_log(LogType::Force, "TimerStats: {:.0f} guest clock reads/s", st.calls / secs);
		for (size_t i = 0; i < std::min<size_t>(v.size(), 16); i++)
			ecdLog_log(LogType::Force, "TimerStats: {:8.0f}/s host +{:x} guest LR {:08x}", v[i].second * 32 / secs, v[i].first >> 32, (uint32)v[i].first);
		st.sites.clear();
		st.calls = 0;
		st.lastDump = now;
	}
}

// thread safe
uint64 PPCTimer_getFromRDTSC()
{
	static const bool s_statsEnabled = [] { if (PerfLog::Tunable("timer_stats", 0) == 0) return false; s_timerStats = new TimerReadStats(); return true; }();
	if (s_statsEnabled) [[unlikely]]
	{
		std::scoped_lock lock(s_clockMutex);
		TimerStats_Record(__builtin_return_address(0), __rdtsc());
	}
	while (true)
	{
		const uint32 version = s_clock.version.load(std::memory_order_acquire);
		const uint64 hostStart = s_clock.hostStart.load(std::memory_order_relaxed), guestStart = s_clock.guestStart.load(std::memory_order_relaxed);
		const uint64 cyclesPerTick = s_clock.cyclesPerTick.load(std::memory_order_relaxed), fraction = s_clock.cyclesPerTickFraction.load(std::memory_order_relaxed);
		const uint32 shift = s_clock.shift.load(std::memory_order_relaxed);
		const uint64 now = HostTicks();
		std::atomic_thread_fence(std::memory_order_acquire);
		if ((version & 1) != 0 || s_clock.version.load(std::memory_order_relaxed) != version) [[unlikely]]
			continue;
		if (shift != ActiveSettings::GetTimerShiftFactor()) [[unlikely]]
		{
			std::scoped_lock lock(s_clockMutex);
			const uint64 changed = HostTicks();
			Restart(changed, CurrentCycles(changed));
			continue;
		}
		return GuestCycles(now, hostStart, guestStart, cyclesPerTick, fraction);
	}
}

void EmuCoreD_FreezeGuestClock(bool frozen)
{
	std::scoped_lock lock(s_clockMutex);
	const uint64 now = HostTicks(), cycles = CurrentCycles(now);
	s_frozen = frozen;
	Restart(now, cycles); // the pause does not count
}

// Quick saves: the game goes on at the time and date of the save
void PPCTimer_State(StateStream& stream)
{
	stream.Section("clock");
	std::scoped_lock lock(s_clockMutex);
	const uint64 now = HostTicks();
	uint64 cycles = CurrentCycles(now);
	stream.Value(cycles);
	stream.Value(ppcCyclesSince2000);
	stream.Value(ppcCyclesSince2000TimerClock);
	stream.Value(ppcCyclesSince2000_UTC);
	stream.Value(ppcMainThreadDECCycleValue);
	stream.Value(ppcMainThreadDECCycleStart);
	if (stream.Loading() && stream.Ok())
		Restart(now, cycles);
}
