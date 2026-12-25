#include "../PPCState.h"
#include "PPCInterpreterInternal.h"
#include "PPCInterpreterHelper.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"

static std::mutex s_unsupportedHLECallsMutex;
static std::unordered_set<uint32> s_unsupportedHLECalls; // addresses of the stubs that were reported already

void PPCInterpreter_handleUnsupportedHLECall(PPCInterpreter_t* hCPU)
{
	// each missing function is reported once, and always: it is the first thing to look at when a game misbehaves
	bool isNew;
	{
		std::unique_lock _l(s_unsupportedHLECallsMutex); // three guest cores get here
		isNew = s_unsupportedHLECalls.emplace(hCPU->instructionPointer).second;
	}
	if (isNew)
	{
		const char* libFuncName = (char*)memory_getPointerFromVirtualOffset(hCPU->instructionPointer + 8);
		ecdLog_log(LogType::Force, "Unsupported lib call: {}", libFuncName);
	}
	hCPU->gpr[3] = 0;
	PPCInterpreter_nextInstruction(hCPU);
}

static constexpr size_t HLE_TABLE_CAPACITY = 0x4000;
HLECALL s_ppcHleTable[HLE_TABLE_CAPACITY]{};
sint32 s_ppcHleTableWriteIndex = 0;
std::mutex s_ppcHleTableMutex;

HLEIDX PPCInterpreter_registerHLECall(HLECALL hleCall, std::string hleName)
{
	std::unique_lock _l(s_ppcHleTableMutex);
	if (s_ppcHleTableWriteIndex >= HLE_TABLE_CAPACITY)
	{
		ecdLog_log(LogType::Force, "HLE table is full");
		ecd_assert(false);
	}
	for (sint32 i = 0; i < s_ppcHleTableWriteIndex; i++)
	{
		if (s_ppcHleTable[i] == hleCall)
		{
			return i;
		}
	}
	ecd_assert(s_ppcHleTableWriteIndex < HLE_TABLE_CAPACITY);
	s_ppcHleTable[s_ppcHleTableWriteIndex] = hleCall;
	HLEIDX funcIndex = s_ppcHleTableWriteIndex;
	s_ppcHleTableWriteIndex++;
	return funcIndex;
}

HLECALL PPCInterpreter_getHLECall(HLEIDX funcIndex)
{
	if (funcIndex < 0 || funcIndex >= HLE_TABLE_CAPACITY)
		return nullptr;
	return s_ppcHleTable[funcIndex];
}

// hle_stats=<seconds>: which system functions the game calls most, and how long the short calls take
std::string osLib_getFunctionName(sint32 functionIndex);

struct HleCount
{
	std::atomic<uint32> calls, waits;
	std::atomic<uint64> ticks;
};
static HleCount s_hleCounts[HLE_TABLE_CAPACITY];

void PPCInterpreter_countedHLECall(PPCInterpreter_t* hCPU, uint32 funcIndex)
{
	const auto now = [] { uint64 t; asm volatile("mrs %0, cntvct_el0" : "=r"(t)); return t; };
	static const uint64 s_perSecond = [] { uint64 f; asm volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f; }();
	static const uint64 s_period = s_perSecond * std::max<sint64>(PerfLog::Tunable("hle_stats", 0), 1);
	static std::atomic<uint64> s_next = now() + s_period;

	const uint64 start = now();
	s_ppcHleTable[funcIndex](hCPU);
	const uint64 end = now();
	HleCount& count = s_hleCounts[funcIndex];
	count.calls.fetch_add(1, std::memory_order_relaxed);
	if (end - start < s_perSecond / 5000)
		count.ticks.fetch_add(end - start, std::memory_order_relaxed);
	else
		count.waits.fetch_add(1, std::memory_order_relaxed); // 0.2 ms: it waited or let another thread run

	uint64 next = s_next.load(std::memory_order_relaxed);
	if (end < next || !s_next.compare_exchange_strong(next, end + s_period))
		return;
	std::vector<std::tuple<uint64, uint32, uint32, sint32>> all;
	for (sint32 i = 0; i < s_ppcHleTableWriteIndex; i++)
	{
		const uint32 calls = s_hleCounts[i].calls.exchange(0), waits = s_hleCounts[i].waits.exchange(0);
		const uint64 ticks = s_hleCounts[i].ticks.exchange(0);
		if (calls)
			all.emplace_back(ticks, calls, waits, i);
	}
	std::sort(all.rbegin(), all.rend());
	std::string text;
	for (size_t i = 0; i < std::min<size_t>(all.size(), 40); i++)
	{
		const auto [ticks, calls, waits, index] = all[i];
		text += fmt::format("\n  {:9.0f}/s {:7.3f} ms/s {:6.0f} ns {:6.0f} waits/s  {}", calls * (double)s_perSecond / s_period, ticks * 1000.0 / s_period,
			ticks * 1e9 / s_perSecond / std::max(calls - waits, 1u), waits * (double)s_perSecond / s_period, osLib_getFunctionName(index));
	}
	ecdLog_log(LogType::Force, "System functions of the last {} s:{}", s_period / s_perSecond, text);
}

std::mutex s_hleLogMutex;

void PPCInterpreter_virtualHLE(PPCInterpreter_t* hCPU, unsigned int opcode)
{
	uint32 hleFuncId = opcode & 0xFFFF;
	if (hleFuncId == 0xFFD0) [[unlikely]]
	{
		s_hleLogMutex.lock();
		PPCInterpreter_handleUnsupportedHLECall(hCPU);
		s_hleLogMutex.unlock();
	}
	else
	{
		// os lib function
		auto hleCall = PPCInterpreter_getHLECall(hleFuncId);
		ecd_assert(hleCall);
		hleCall(hCPU);
	}
}