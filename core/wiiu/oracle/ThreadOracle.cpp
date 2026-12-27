// SPDX-License-Identifier: GPL-3.0-or-later
// Guest threads under the real scheduler, on all three cores: mutexes and conditions that everybody wants at once, and
// who gets the CPU when two threads are equally important. A development tool for the device's shell, never part of the app.
#include "Oracle.h"

#include "Cafe/HW/Espresso/PPCState.h"
#include "Cafe/HW/Espresso/Recompiler/PPCRecompiler.h"
#include "Cafe/HW/MMU/MMU.h"
#include "Cafe/OS/RPL/PPCCallable.h"
#include "Cafe/OS/RPL/rpl.h"
#include "Cafe/OS/RPL/rpl_structs.h"
#include "Cafe/OS/libs/coreinit/coreinit_Alarm.h"
#include "Cafe/OS/libs/coreinit/coreinit_Memory.h"
#include "Cafe/OS/libs/coreinit/coreinit_Thread.h"
#include "Cafe/OS/common/OSCommon.h"
#include "Cafe/OS/libs/gx2/GX2_Misc.h"

#include <chrono>
#include <cstring>
#include <thread>

void PPCTimer_start();
extern std::vector<RPLModule*> s_rplModuleList;
MPTR _generateTrampolineFarJump(RPLModule* rplLoaderContext, MPTR destAddr);

std::atomic_bool g_emucoredPaused{false}; // the bridge has it in the app

namespace oracle
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using namespace coreinit;

		constexpr uint32 kThreads = 0x20000000, kThreadSize = 0x1000, kStacks = 0x22000000, kStackSize = 0x4000, kMaxThreads = 0x1000;
		constexpr uint32 kObjects = 0x21800000, kCodeSpace = 0x02000000, kCodeSize = 0x400000;
		constexpr uint32 kPriority = 16;

		template<typename T>
		T* At(uint32 address) { return (T*)memory_getPointerFromVirtualOffset(address); }

		std::atomic<uint32> s_finished, s_errors;
		uint32 s_nextThread = 0, s_nextCode = 0;

		// a new thread for every run: the system still has the old ones in its lists
		OSThread_t* MakeThread(uint32 entry, uint32 core, uint32 argument, uint32 pointer = 0)
		{
			const uint32 index = s_nextThread++;
			if (index >= kMaxThreads)
			{
				printf("no room for more threads, take a smaller count\n");
				exit(2);
			}
			OSThread_t* thread = At<OSThread_t>(kThreads + index * kThreadSize);
			memset((void*)thread, 0, sizeof(OSThread_t));
			OSCreateThreadType(thread, entry, (sint32)argument, pointer ? At<void>(pointer) : nullptr, At<void>(kStacks + (index + 1) * kStackSize), kStackSize, kPriority, 1 << core, OSThread_t::THREAD_TYPE::TYPE_APP);
			OSDetachThread(thread); // nobody joins it, and the system lists no more than 256
			return thread;
		}

		uint32 PlaceCode(const std::vector<uint32>& code)
		{
			const uint32 address = kCodeSpace + 0x1000 + s_nextCode;
			s_nextCode += (uint32)code.size() * 4 + 64;
			for (uint32 i = 0; i < code.size(); i++)
				memory_writeU32(address + i * 4, code[i]);
			return address;
		}

		template<typename F>
		bool WaitFor(F&& done, std::chrono::milliseconds limit)
		{
			const auto end = Clock::now() + limit;
			while (!done())
			{
				if (Clock::now() > end)
					return false;
				std::this_thread::sleep_for(std::chrono::microseconds(200));
			}
			return true;
		}

		// ---- One mutex, six threads. The numbers behind it have to stay equal, and nobody may wait forever ----
		struct Contest
		{
			OSMutex mutex;
			OSCond cond;
			uint32 first, second, turn;
		};
		uint32 s_rounds;

		Contest& TheContest() { return *At<Contest>(kObjects); }

		void Contender(PPCInterpreter_t* hCPU)
		{
			const uint32 me = hCPU->gpr[3];
			Contest& contest = TheContest();
			for (uint32 i = 0; i < s_rounds; i++)
			{
				if (i % 7 == me)
				{
					if (!OSTryLockMutex(&contest.mutex))
						OSLockMutex(&contest.mutex);
				}
				else
					OSLockMutex(&contest.mutex);
				if (contest.first != contest.second || contest.mutex.lockCount != 1)
					s_errors++;
				contest.first++;
				if (i % 3 == 0) // locked twice
				{
					OSLockMutex(&contest.mutex);
					if (contest.mutex.lockCount != 2)
						s_errors++;
					OSUnlockMutex(&contest.mutex);
				}
				contest.second++;
				OSUnlockMutex(&contest.mutex);
			}
			s_finished++;
			OSExitThread(0);
		}

		// ---- Three threads pass a turn around with a condition, which gives the mutex away and takes it back ----
		void Passer(PPCInterpreter_t* hCPU)
		{
			const uint32 me = hCPU->gpr[3];
			Contest& contest = TheContest();
			for (uint32 i = 0; i < s_rounds; i++)
			{
				OSLockMutex(&contest.mutex);
				while (contest.turn % 3 != me)
					OSWaitCond(&contest.cond, &contest.mutex);
				if (contest.first != contest.second || contest.mutex.lockCount != 1)
					s_errors++;
				contest.first++, contest.turn++, contest.second++;
				OSSignalCond(&contest.cond);
				OSUnlockMutex(&contest.mutex);
			}
			s_finished++;
			OSExitThread(0);
		}

		int RunContest(const char* name, uint32 entry, uint32 threads, uint32 runs, uint32 rounds)
		{
			uint32 wrong = 0;
			s_rounds = rounds;
			const auto start = Clock::now();
			for (uint32 run = 0; run < runs; run++)
			{
				Contest& contest = TheContest();
				OSInitMutex(&contest.mutex);
				OSInitCond(&contest.cond);
				contest.first = contest.second = contest.turn = 0;
				s_finished = s_errors = 0;
				std::vector<OSThread_t*> all;
				for (uint32 i = 0; i < threads; i++)
					all.push_back(MakeThread(entry, i % 3, i));
				for (OSThread_t* thread : all)
					OSResumeThread(thread);
				const bool done = WaitFor([&] { return s_finished == threads; }, std::chrono::seconds(20));
				if (done && s_errors == 0 && contest.first == threads * rounds && contest.second == contest.first)
					continue;
				wrong++;
				printf("  %s, run %u: %u of %u threads finished, %u of %u rounds, %u broken; owner %08x, locked %d times\n", name, run, s_finished.load(), threads, contest.first,
					threads * rounds, s_errors.load(), contest.mutex.owner.GetMPTR(), (sint32)contest.mutex.lockCount);
				if (!done)
					break; // the threads still hang on the mutex
			}
			const double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count() / ((double)runs * threads * rounds);
			printf("%s %-10s %u runs, %u wrong, %.2f us each\n", wrong ? "DIFFERENT" : "same     ", name, runs, wrong, us);
			fflush(stdout);
			return wrong ? 1 : 0;
		}

		// ---- Two threads of equal priority on one core ----
		constexpr uint32 kFlag = kObjects + 0x1000; // +0: the second has run, +4: the first has begun, +8: the first is through
		std::atomic<sint64> s_secondRan;
		std::atomic<uint32> s_firstWasThrough;

		void Second(PPCInterpreter_t* hCPU)
		{
			s_firstWasThrough = memory_readU32(kFlag + 8);
			s_secondRan = Clock::now().time_since_epoch().count();
			memory_writeU32(kFlag, 1);
			s_finished++;
			OSExitThread(0);
		}

		// How long the second waits for its turn while the first runs <code>
		int RunEqual(const char* name, uint32 code, uint32 runs, bool waits)
		{
			double longest = 0, sum = 0;
			uint32 wrong = 0;
			for (uint32 run = 0; run < runs; run++)
			{
				for (uint32 i = 0; i < 4; i++)
					memory_writeU32(kFlag + i * 4, 0);
				s_finished = 0, s_secondRan = 0;
				OSThread_t* first = MakeThread(code, 2, 0, kFlag);
				OSThread_t* second = MakeThread(RPLLoader_MakePPCCallable<Second>(), 2, 0);
				OSResumeThread(first);
				bool done = WaitFor([&] { return memory_readU32(kFlag + 4) != 0; }, std::chrono::seconds(5));
				const sint64 start = Clock::now().time_since_epoch().count();
				OSResumeThread(second);
				done = done && WaitFor([&] { return s_finished == 1 && memory_readU32(kFlag + 8) != 0; }, std::chrono::seconds(20));
				const double ms = std::chrono::duration<double, std::milli>(Clock::duration(s_secondRan - start)).count();
				sum += ms, longest = std::max(longest, ms);
				// a thread that waits in circles gives way soon, one that works is never interrupted by an equal one
				const bool good = done && (waits ? ms < 50 : s_firstWasThrough != 0);
				if (good)
					continue;
				if (wrong++ < 3)
					printf("  %s, run %u: %s, the second ran after %.2f ms, %s\n", name, run, done ? "done" : "never done", ms, s_firstWasThrough ? "after the first" : "in between");
				if (!done)
					break;
			}
			printf("%s %-10s %u runs, %u wrong, the second waits %.2f ms, at most %.2f\n", wrong ? "DIFFERENT" : "same     ", name, runs, wrong, sum / runs, longest);
			fflush(stdout);
			return wrong ? 1 : 0;
		}

		// ---- A game starts its render thread first and prepares what that thread needs only then. GX2Init gives it the time ----
		void Renderer(PPCInterpreter_t* hCPU)
		{
			memory_writeU32(kFlag + 4, 1);
			GX2::WaitForChipStart();
			s_errors = memory_readU32(kFlag + 8) == 0; // nothing prepared yet
			s_finished++;
			OSExitThread(0);
		}

		int RunChipStart(uint32 prepare, uint32 runs)
		{
			uint32 wrong = 0;
			for (uint32 run = 0; run < runs; run++)
			{
				for (uint32 i = 0; i < 4; i++)
					memory_writeU32(kFlag + i * 4, 0);
				s_finished = 0, s_errors = 0;
				OSResumeThread(MakeThread(RPLLoader_MakePPCCallable<Renderer>(), 0, 0));
				// on the same core every other time: it must not hold the core while it waits
				const bool begun = WaitFor([&] { return memory_readU32(kFlag + 4) != 0; }, std::chrono::seconds(5));
				OSResumeThread(MakeThread(prepare, run % 2, 0, kFlag));
				const bool done = begun && WaitFor([&] { return s_finished == 1 && memory_readU32(kFlag + 8) != 0; }, std::chrono::seconds(20));
				wrong += !done || s_errors != 0;
				if (!done)
					break;
			}
			printf("%s %-10s %u runs, %u wrong\n", wrong ? "DIFFERENT" : "same     ", "chipstart", runs, wrong);
			fflush(stdout);
			return wrong ? 1 : 0;
		}

		// ---- A job queue without a lock: one core writes the job and then how many there are, another one the other way round ----
		constexpr uint32 kQueue = kObjects + 0x10000, kJobs = 0x8000; // +0: jobs written, +0x80: jobs taken, +0x100: the jobs

		void ProducerDone(PPCInterpreter_t* hCPU)
		{
			s_finished++;
			OSExitThread(0);
		}

		void ConsumerDone(PPCInterpreter_t* hCPU)
		{
			s_errors = hCPU->gpr[3];
			s_finished++;
			OSExitThread(0);
		}

		int RunQueue(uint32 producer, uint32 consumer, uint32 runs)
		{
			uint32 wrong = 0, empty = 0;
			for (uint32 run = 0; run < runs; run++)
			{
				memset(At<void>(kQueue), 0, 0x100 + kJobs * 4);
				s_finished = 0, s_errors = 0;
				OSResumeThread(MakeThread(consumer, 1, kJobs, kQueue));
				OSResumeThread(MakeThread(producer, 2, kJobs, kQueue));
				const bool done = WaitFor([&] { return s_finished == 2; }, std::chrono::seconds(20));
				empty += s_errors;
				wrong += !done || s_errors != 0;
				if (!done || s_errors != 0)
					printf("  queue, run %u: %u of 2 threads finished, %u empty; %u jobs written, %u taken\n", run, s_finished.load(), s_errors.load(), memory_readU32(kQueue), memory_readU32(kQueue + 0x80));
				if (!done)
					break;
			}
			printf("%s %-10s %u runs, %u wrong, %u empty jobs\n", wrong ? "DIFFERENT" : "same     ", "queue", runs, wrong, empty);
			fflush(stdout);
			return wrong ? 1 : 0;
		}
		// ---- A lock that games make themselves: taken with lwarx/stwcx., opened with a barrier of coreinit and a store. The numbers
		// behind it must not lose a count ----
		constexpr uint32 kLock = kObjects + 0x8000, kCounters = 6, kCounterStep = 0x100, kCounts = 100000;

		int RunLock(const char* name, uint32 worker, uint32 runs)
		{
			uint32 wrong = 0, lost = 0;
			for (uint32 run = 0; run < runs; run++)
			{
				memset(At<void>(kLock), 0, kCounterStep * (kCounters + 1));
				s_finished = 0;
				for (uint32 core = 0; core < 3; core++)
					OSResumeThread(MakeThread(worker, core, kCounts, kLock));
				const bool done = WaitFor([&] { return s_finished == 3; }, std::chrono::seconds(20));
				uint32 missing = 0;
				for (uint32 i = 1; i <= kCounters; i++)
					missing += kCounts * 3 - memory_readU32(kLock + i * kCounterStep);
				wrong += !done || missing != 0;
				lost += missing;
				if (!done)
					break;
			}
			printf("%s %-10s %u runs, %u wrong, %u counts lost\n", wrong ? "DIFFERENT" : "same     ", name, runs, wrong, lost);
			fflush(stdout);
			return wrong ? 1 : 0;
		}
	} // namespace

	int RunThreads(const Settings& settings)
	{
		memory_init();
		memory_mapForCurrentTitle();
		PPCRecompiler_init();
		PPCRecompiler_allocateRange(kCodeSpace, kCodeSize);
		ppcCyclesSince2000 = ESPRESSO_CORE_CLOCK; // any time will do
		PPCTimer_start();
		RPLLoader_InitState();
		RPLLoader_LoadCoreinit();
		static RPLModule s_game{}; // the default threads want to see a loaded game
		s_rplModuleList.push_back(&s_game);
		InitializeThread();
		InitializeAlarm();
		OSSchedulerBegin(3);

		// r4 = kFlag, r3 = 0
		constexpr uint32 kSync = 0x7C0004AC, kBlr = 0x4E800020;
		const uint32 waiting = PlaceCode({
			0x38A00001, // li r5, 1
			0x90A40004, // stw r5, 4(r4)
			0x80C40000, // lwz r6, 0(r4)
			0x28060000, // cmplwi r6, 0
			0x4182FFF8, // beq -8
			kSync,
			0x90A40008, // stw r5, 8(r4)
			0x38600000, kBlr});
		// the rounds take about 80 ms: longer than any slice, shorter than the 200 ms after which every thread gives way
		const uint32 working = PlaceCode({
			0x38A00001, 0x90A40004,
			0x3CE00900, // lis r7, 0x0900
			0x39000000, // li r8, 0
			0x39080001, // addi r8, r8, 1
			0x7C083840, // cmplw r8, r7
			0x4082FFF8, // bne -8
			0x90A40008, 0x38600000, kBlr});
		// nothing but the counter register changes
		const uint32 counting = PlaceCode({
			0x38A00001, 0x90A40004,
			0x3CE000C0, 0x7CE903A6, // mtctr r7
			0x42000000, // bdnz 0
			0x90A40008, 0x38600000, kBlr});

		// about 2 ms of preparation
		const uint32 preparing = PlaceCode({
			0x38A00001, 0x90A40004,
			0x3CE00010, 0x7CE903A6, 0x42000000,
			0x90A40008, 0x38600000, kBlr});

		// r3 = how many jobs, r4 = the queue
		const auto jumpTo = [](uint32 function) { // lis, ori, mtctr, bctr
			return std::array<uint32, 4>{0x3D800000 | function >> 16, 0x618C0000 | (function & 0xFFFF), 0x7D8903A6, 0x4E800420};
		};
		const auto toProducer = jumpTo(RPLLoader_MakePPCCallable<ProducerDone>()), toConsumer = jumpTo(RPLLoader_MakePPCCallable<ConsumerDone>());
		const uint32 producer = PlaceCode({
			0x38A00000, // li r5, 0
			0x38E40100, // addi r7, r4, 0x100
			0x54A8103A, // slwi r8, r5, 2
			0x38A50001, // addi r5, r5, 1
			0x7CA7412E, // stwx r5, r7, r8		the job
			0x7D202028, // lwarx r9, 0, r4
			0x7CA0212D, // stwcx. r5, 0, r4		how many there are
			0x4082FFF8, // bne -8
			0x1D652F35, // mulli r11, r5, 12085	some rounds of nothing, so that the cores meet in every way
			0x556BC6FE, // rlwinm r11, r11, 24, 27, 31
			0x396B0001, 0x7D6903A6, 0x42000000, // addi r11, r11, 1; mtctr r11; bdnz 0
			0x7C051840, // cmplw r5, r3
			0x4082FFD0, // bne -48
			toProducer[0], toProducer[1], toProducer[2], toProducer[3]});
		const uint32 consumer = PlaceCode({
			0x7C661B78, // mr r6, r3
			0x38600000, // li r3, 0				empty jobs
			0x38E40100, // addi r7, r4, 0x100
			0x39440080, // addi r10, r4, 0x80
			0x80AA0000, // lwz r5, 0(r10)
			0x81040000, // lwz r8, 0(r4)
			0x7C054040, // cmplw r5, r8
			0x4182FFF8, // beq -8				wait for one more
			0x54A8103A, // slwi r8, r5, 2
			0x7D27402E, // lwzx r9, r7, r8
			0x28090000, // cmplwi r9, 0
			0x40820008, // bne +8
			0x38630001, // addi r3, r3, 1
			0x7D005028, // lwarx r8, 0, r10
			0x39080001, // addi r8, r8, 1
			0x7D00512D, // stwcx. r8, 0, r10
			0x4082FFF4, // bne -12
			0x1D684C1B, // mulli r11, r8, 19483	some rounds of nothing, so that the cores meet in every way
			0x556BC6FE, // rlwinm r11, r11, 24, 27, 31
			0x396B0001, 0x7D6903A6, 0x42000000, // addi r11, r11, 1; mtctr r11; bdnz 0
			0x7C083040, // cmplw r8, r6
			0x4082FFB4, // bne -76
			toConsumer[0], toConsumer[1], toConsumer[2], toConsumer[3]});

		// r3 = the lock
		const uint32 acquire = PlaceCode({
			0x7CA01828, // lwarx r5, 0, r3
			0x2C050000, // cmpwi r5, 0
			0x4082FFF8, // bne -8
			0x38C00001, // li r6, 1
			0x7CC0192D, // stwcx. r6, 0, r3
			0x4082FFEC, // bne -20
			kBlr});
		// r3 = how many counts, r4 = the lock. Taking the lock is a function of its own, as in the games: only functions with
		// lwarx/stwcx. have all their accesses in order anyway
		const auto lockWorker = [&](uint32 barrier) {
			const auto toDone = jumpTo(RPLLoader_MakePPCCallable<ProducerDone>());
			std::vector<uint32> code{
				0x7C7F1B78, // mr r31, r3
				0x7C9E2378, // mr r30, r4
				0x7FC3F378, // mr r3, r30
				0x3D800000 | acquire >> 16, 0x618C0000 | (acquire & 0xFFFF), 0x7D8903A6, 0x4E800421}; // bctrl
			for (uint32 i = 0; i < kCounters; i++) // lwz r7; addi r7, r7, 1; stw r7
				code.insert(code.end(), {0x80FE0000 | (kCounterStep * (i + 1)), 0x38E70001, 0x90FE0000 | (kCounterStep * (i + 1))});
			code.insert(code.end(), {barrier,
				0x39000000, 0x911E0000, // li r8, 0; stw r8, 0(r30)
				0x37FFFFFF}); // addic. r31, r31, -1
			code.push_back(0x40820000 | ((8 - (uint32)code.size() * 4) & 0xFFFC)); // bne, back to where the lock is taken
			code.insert(code.end(), toDone.begin(), toDone.end());
			return PlaceCode(code);
		};

		const uint32 runs = settings.count ? settings.count : 20;
		const auto wanted = [&](std::string_view name) { return settings.filter.empty() || name.find(settings.filter) != std::string_view::npos; };
		int result = 0;
		if (wanted("mutex"))
			result |= RunContest("mutex", RPLLoader_MakePPCCallable<Contender>(), 6, runs, 20000);
		if (wanted("condition"))
			result |= RunContest("condition", RPLLoader_MakePPCCallable<Passer>(), 3, runs, 3000);
		if (wanted("queue"))
			result |= RunQueue(producer, consumer, runs * 3);
		if (wanted("lock"))
		{
			InitializeMemory();
			static VHeap s_heap(RPLLoader_AllocateTrampolineCodeSpace(0x8000), 0x8000);
			s_game.heapTrampolineArea.setBaseAllocator(&s_heap);
			for (const char* name : {"OSMemoryBarrier", "OSCoherencyBarrier", "OSEnforceInorderIO"})
			{
				// the way the loader links a game to it: a function we do not have would do nothing and lose counts
				const uint32 import = rpl_mapHLEImport(&s_game, "coreinit", name, true);
				const uint32 linked = _generateTrampolineFarJump(&s_game, import);
				const bool isInline = memory_readU32(linked) == 0x7C0004AC && memory_readU32(linked + 4) == 0x4E800020; // sync; blr
				printf("%s %s\n", isInline ? "same      barrier   " : "DIFFERENT barrier   ", name);
				result |= isInline ? 0 : 1;
				result |= RunLock("lock call", lockWorker(0x48000003 | import), runs);
				result |= RunLock("lock", lockWorker(0x48000003 | linked), runs);
			}
		}
		if (settings.filter == "nobarrier") // how often it goes wrong on this device without one
			RunLock("nobarrier", lockWorker(0x60000000), runs);
		if (wanted("chipstart"))
			result |= RunChipStart(preparing, runs);
		if (wanted("waiting"))
			result |= RunEqual("waiting", waiting, runs, true);
		if (wanted("working"))
			result |= RunEqual("working", working, 5, false);
		if (wanted("counting"))
			result |= RunEqual("counting", counting, 5, false);
		return result;
	}
} // namespace oracle
