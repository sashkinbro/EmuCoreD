// SPDX-License-Identifier: GPL-3.0-or-later
// `saves`: the variables of the system libraries that a quick save must bring back. Each of them is filled with something
// recognizable, saved, spoilt and loaded, also into a process whose guest memory lies elsewhere in the host's.
#include "Common/precompiled.h"
#include "Cafe/HW/Espresso/Const.h"
#include "Cafe/HW/Espresso/PPCState.h"
#include "Cafe/HW/MMU/MMU.h"
#include "Cafe/OS/libs/coreinit/coreinit_MEM.h"
#include "Oracle.h"
#include "bridge/SavedValues.h"

#include <array>
#include <cstring>

namespace coreinit
{
	extern uint8 lcCacheMask[Espresso::CORE_COUNT][32];
	extern uint32 lcAllocatedBlocks[Espresso::CORE_COUNT];
	extern uint32 LCIsEnabled[Espresso::CORE_COUNT];
	extern std::array<uint32, 3> gHeapFillValues;
	extern std::array<MEMHeapBase*, 9> sHeapBaseHandle;
	extern MEMHeapBase* gDefaultHeap;
	void coreinitExport_LCDisableDMA(PPCInterpreter_t* hCPU);
} // namespace coreinit

namespace
{
	template<typename T>
	void Fill(T& value, uint8_t with) { std::memset((void*)&value, with, sizeof(value)); }

	template<typename T>
	bool Holds(const T& value, uint8_t what)
	{
		for (size_t i = 0; i < sizeof(value); i++)
			if (((const uint8_t*)&value)[i] != what)
				return false;
		return true;
	}
} // namespace

int oracle::RunSaves(const Settings& settings)
{
	uint32 checks = 0, wrong = 0;
	auto check = [&](bool ok, const char* what) {
		checks++;
		if (!ok)
		{
			wrong++;
			printf("%s is lost\n", what);
		}
	};
	uint8* const before = memory_base;
	constexpr uint32 kHeap = 0x10203040;
	uint8 room[64]; // stands for the guest's memory: only addresses are counted from it
	memory_base = room;
	auto plain = [](uint8_t with) {
		Fill(coreinit::lcCacheMask, with);
		Fill(coreinit::lcAllocatedBlocks, with);
		Fill(coreinit::LCIsEnabled, with);
		Fill(coreinit::gHeapFillValues, with);
	};
	plain(0x5A);
	coreinit::sHeapBaseHandle.fill(nullptr);
	coreinit::sHeapBaseHandle[1] = (coreinit::MEMHeapBase*)(memory_base + kHeap);
	coreinit::gDefaultHeap = (coreinit::MEMHeapBase*)(memory_base + kHeap + 64);

	StateStream saved;
	SavedValue::State(saved);
	check(saved.Ok(), "the state");

	plain(0);
	coreinit::sHeapBaseHandle.fill(nullptr);
	coreinit::gDefaultHeap = nullptr;
	memory_base = room + 32; // another process
	StateStream loaded(saved.Take());
	SavedValue::State(loaded);
	check(loaded.Ok() && loaded.Left() == 0, "the end of the state");
	check(Holds(coreinit::lcCacheMask, 0x5A), "what is taken of the locked cache");
	check(Holds(coreinit::lcAllocatedBlocks, 0x5A), "how much is taken of the locked cache");
	check(Holds(coreinit::LCIsEnabled, 0x5A), "whether the locked cache is on");
	check(Holds(coreinit::gHeapFillValues, 0x5A), "a list of numbers");
	check((uint8*)coreinit::sHeapBaseHandle[1] == memory_base + kHeap && !coreinit::sHeapBaseHandle[0], "a list of heaps");
	check((uint8*)coreinit::gDefaultHeap == memory_base + kHeap + 64, "the default heap");
	memory_base = before;

	printf("saves: %u checks, %u wrong\n", checks, wrong);
	return wrong ? 1 : 0;
}
