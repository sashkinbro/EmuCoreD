#include "bridge/DirectLinks.h"
#include "Cafe/HW/Espresso/Interpreter/PPCInterpreterInternal.h"
#include "PPCFunctionBoundaryTracker.h"
#include "PPCRecompiler.h"
#include "PPCRecompilerIml.h"
#include "util/containers/RangeStore.h"
#include "Cafe/OS/libs/coreinit/coreinit_CodeGen.h"
#include "config/ActiveSettings.h"
#include "config/EcdConfig.h"
#include "config/LaunchSettings.h"
#include "Common/ExceptionHandler/ExceptionHandler.h"
#include "util/helpers/fspinlock.h"
#include "util/helpers/helpers.h"
#include "util/MemMapper/MemMapper.h"

#include "IML/IML.h"
#include "IML/IMLRegisterAllocator.h"
#include "PPCRecompilerAhead.h"
#include "PPCRecompilerMemory.h"
#include "BackendAArch64/BackendAArch64.h"
#include "util/highresolutiontimer/HighResolutionTimer.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"

#define PPCREC_FORCE_SYNCHRONOUS_COMPILATION	0 // if 1, then function recompilation will block and execute on the thread that called PPCRecompiler_visitAddressNoBlock
#define PPCREC_LOG_RECOMPILATION_RESULTS		0

struct ppcInvalidationRange
{
	MPTR startAddress;
	uint32 size;
	uint64 serial;
};

// a function that is being translated
struct ppcRecompilerJob
{
	bool isActive{};
	uint32 rangeStart{}, rangeEnd{}; // empty until it is known
	uint64 serial{};				 // of the last invalidation before it started
	std::vector<MPTR> waiting;		 // entry points of the same function which others asked for in the meantime
};

struct ppcRecompilerFuncRange
{
	MPTR	ppcStart;
	uint32  ppcSize;
	void*   x86Start;
	size_t  x86Size;
};

struct
{
	std::atomic_bool initialized{false};
	FSpinlock recompilerSpinlock;
	std::queue<MPTR> targetQueue;
	std::vector<ppcInvalidationRange> invalidationRanges; // those that running jobs may have to know about
	uint64 invalidationSerial{0};
	std::array<ppcRecompilerJob, 16> jobs;
	std::atomic_int_fast32_t recompilerEnableCount{0};
	// recompiler threads
	std::vector<std::thread> workerThreads;
	std::atomic<uint32> work{0}; // goes up with every new entry of the queue
	std::atomic_bool workerThreadStopSignal{false};
	// function storage
	RangeStore<PPCRecFunction_t*, uint32, 7703, 0x2000> functionStorage;
}s_ppcRecompilerState;

void ATTR_MS_ABI (*PPCRecompiler_enterRecompilerCode)(uint64 codeMem, uint64 ppcInterpreterInstance);
void ATTR_MS_ABI (*PPCRecompiler_leaveRecompilerCode_visited)();
void ATTR_MS_ABI (*PPCRecompiler_leaveRecompilerCode_unvisited)();

PPCRecompilerInstanceData_t* ppcRecompilerInstanceData;

#if PPCREC_FORCE_SYNCHRONOUS_COMPILATION
static std::mutex s_singleRecompilationMutex;
#endif

bool PPCRecompiler_recompileAtAddress(uint32 address);

static void PPCRecompiler_announceWork()
{
	s_ppcRecompilerState.work.fetch_add(1);
	s_ppcRecompilerState.work.notify_one();
}

class PPCRecompilerJobScope
{
  public:
	PPCRecompilerJobScope()
	{
		while (true)
		{
			std::lock_guard lock(s_ppcRecompilerState.recompilerSpinlock);
			auto& jobs = s_ppcRecompilerState.jobs;
			const auto it = std::find_if(jobs.begin(), jobs.end(), [](const ppcRecompilerJob& j) { return !j.isActive; });
			if (it == jobs.end())
				continue;
			m_job = &*it;
			m_job->isActive = true;
			m_job->rangeStart = m_job->rangeEnd = 0;
			m_job->serial = s_ppcRecompilerState.invalidationSerial;
			return;
		}
	}

	~PPCRecompilerJobScope()
	{
		size_t added;
		{
			std::lock_guard lock(s_ppcRecompilerState.recompilerSpinlock);
			added = m_job->waiting.size();
			for (MPTR address : m_job->waiting)
				s_ppcRecompilerState.targetQueue.emplace(address);
			m_job->waiting.clear();
			m_job->isActive = false;
			uint64 oldest = s_ppcRecompilerState.invalidationSerial;
			for (const ppcRecompilerJob& job : s_ppcRecompilerState.jobs)
				if (job.isActive)
					oldest = std::min(oldest, job.serial);
			std::erase_if(s_ppcRecompilerState.invalidationRanges, [&](const ppcInvalidationRange& r) { return r.serial <= oldest; });
		}
		for (size_t i = 0; i < added; i++)
			PPCRecompiler_announceWork();
	}

	// False when another thread translates this function already: it takes care of the address. The lock is held
	bool Claim(uint32 rangeStart, uint32 rangeEnd, MPTR address)
	{
		for (ppcRecompilerJob& job : s_ppcRecompilerState.jobs)
		{
			if (&job == m_job || !job.isActive || job.rangeStart >= rangeEnd || rangeStart >= job.rangeEnd)
				continue;
			job.waiting.push_back(address);
			return false;
		}
		m_job->rangeStart = rangeStart;
		m_job->rangeEnd = rangeEnd;
		return true;
	}

	uint64 Serial() const { return m_job->serial; }

	// others wait for a translation of this address too. The lock is held
	bool IsAwaited(MPTR address) const
	{
		return std::find(m_job->waiting.begin(), m_job->waiting.end(), address) != m_job->waiting.end();
	}

  private:
	ppcRecompilerJob* m_job;
};

// this function does never block and can fail if the recompiler lock cannot be acquired immediately
void PPCRecompiler_visitAddressNoBlock(uint32 enterAddress)
{
#if PPCREC_FORCE_SYNCHRONOUS_COMPILATION
	if (ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4] != PPCRecompiler_leaveRecompilerCode_unvisited)
		return;
	s_ppcRecompilerState.recompilerSpinlock.lock();
	if (ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4] != PPCRecompiler_leaveRecompilerCode_unvisited)
	{
		s_ppcRecompilerState.recompilerSpinlock.unlock();
		return;
	}
	ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4] = PPCRecompiler_leaveRecompilerCode_visited;
	s_ppcRecompilerState.recompilerSpinlock.unlock();
	s_singleRecompilationMutex.lock();
	if (ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4] == PPCRecompiler_leaveRecompilerCode_visited)
	{
		PPCRecompiler_recompileAtAddress(enterAddress);
	}
	s_singleRecompilationMutex.unlock();
	return;
#endif
	// quick read-only check without lock
	if (ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4] != PPCRecompiler_leaveRecompilerCode_unvisited)
		return;
	// try to acquire lock
	if (!s_ppcRecompilerState.recompilerSpinlock.try_lock())
		return;
	auto funcPtr = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4];
	if (funcPtr != PPCRecompiler_leaveRecompilerCode_unvisited)
	{
		// was visited since previous check
		s_ppcRecompilerState.recompilerSpinlock.unlock();
		return;
	}
	// add to recompilation queue and flag as visited
	s_ppcRecompilerState.targetQueue.emplace(enterAddress);
	ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4] = PPCRecompiler_leaveRecompilerCode_visited;

	s_ppcRecompilerState.recompilerSpinlock.unlock();
	PPCRecompiler_announceWork();
}

void PPCRecompiler_recompileIfUnvisited(uint32 enterAddress)
{
	if (s_ppcRecompilerState.recompilerEnableCount <= 0)
		return;
	PPCRecompiler_visitAddressNoBlock(enterAddress);
}

void PPCRecompiler_enter(PPCInterpreter_t* hCPU, PPCREC_JUMP_ENTRY funcPtr)
{
	PPCRecompiler_enterRecompilerCode((uint64)funcPtr, (uint64)hCPU);
	// after leaving recompiler prematurely attempt to recompile the code at the new location
	if (hCPU->remainingCycles > 0)
	{
		PPCRecompiler_visitAddressNoBlock(hCPU->instructionPointer);
	}
}

void PPCRecompiler_attemptEnterWithoutRecompile(PPCInterpreter_t* hCPU, uint32 enterAddress)
{
	ecd_assert_debug(hCPU->instructionPointer == enterAddress);
	if (s_ppcRecompilerState.recompilerEnableCount <= 0)
		return;
	auto funcPtr = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4];
	if (funcPtr != PPCRecompiler_leaveRecompilerCode_unvisited && funcPtr != PPCRecompiler_leaveRecompilerCode_visited)
	{
		ecd_assert_debug(ppcRecompilerInstanceData != nullptr);
		PPCRecompiler_enter(hCPU, funcPtr);
	}
}

void PPCRecompiler_attemptEnter(PPCInterpreter_t* hCPU, uint32 enterAddress)
{
	ecd_assert_debug(hCPU->instructionPointer == enterAddress);
	if (s_ppcRecompilerState.recompilerEnableCount <= 0)
		return;
	if (hCPU->remainingCycles <= 0)
		return;
	auto funcPtr = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4];
	if (funcPtr == PPCRecompiler_leaveRecompilerCode_unvisited)
	{
		PPCRecompiler_visitAddressNoBlock(enterAddress);
	}
	else if (funcPtr != PPCRecompiler_leaveRecompilerCode_visited)
	{
		// enter
		ecd_assert_debug(ppcRecompilerInstanceData != nullptr);
		PPCRecompiler_enter(hCPU, funcPtr);
	}
}
bool PPCRecompiler_ApplyIMLPasses(ppcImlGenContext_t& ppcImlGenContext);
bool PPCRecompiler_GetInlineCallee(uint32 callAddress, PPCFunctionBoundaryTracker::PPCRange_t& callee);

PPCRecFunction_t* PPCRecompiler_recompileFunction(PPCFunctionBoundaryTracker::PPCRange_t range, std::set<uint32>& entryAddresses, std::vector<std::pair<MPTR, uint32>>& entryPointsOut, PPCFunctionBoundaryTracker& boundaryTracker, bool inlineCalls)
{
	if (range.startAddress >= PPC_REC_CODE_AREA_END)
	{
		ecdLog_log(LogType::Force, "Attempting to recompile function outside of allowed code area");
		return nullptr;
	}
	{
		// diagnostics: perf/tuning.txt jit_skip_lo/jit_skip_hi (decimal guest addresses) leave the functions overlapping
		// [lo, hi) to the interpreter, to tell recompiler bugs apart from emulation bugs elsewhere
		static const uint32 s_skipLo = (uint32)PerfLog::Tunable("jit_skip_lo", 0);
		static const uint32 s_skipHi = (uint32)PerfLog::Tunable("jit_skip_hi", 0);
		if (s_skipHi > s_skipLo && range.startAddress < s_skipHi && (range.startAddress + range.length) > s_skipLo)
		{
			PerfLog::JitFailure(range.startAddress, range.length, "jit_skip");
			return nullptr;
		}
		// jit_reject=<mask>: functions with an instruction of a marked class stay in the interpreter, to find which kind of
		// instruction the recompiler gets wrong. 1 float arithmetic, 2 paired singles, 4 float loads/stores, 8 integer
		// multiply/divide, 16 carry arithmetic, 32 rotates/shifts, 64 condition register ops, 128 every function.
		// jit_reject_lo/hi (decimal addresses) limit it to functions starting in [lo, hi)
		// jit_rop1..jit_rop16=<primary*1000+extended opcode>: also leave functions with one of these float instructions to the
		// interpreter (A-form ops of 59/63 use the 5-bit extended opcode, e.g. 63029 fmadd, 63012 frsp, 59024 fres)
		static const std::vector<uint32> s_rejectOps = [] {
			std::vector<uint32> ops;
			for (int i = 1; i <= 16; i++)
				if (const sint64 v = PerfLog::Tunable(fmt::format("jit_rop{}", i), 0); v > 0)
					ops.push_back((uint32)v);
			return ops;
		}();
		static const uint32 s_ropLo = (uint32)PerfLog::Tunable("jit_rop_lo", 0);
		static const uint32 s_ropHi = (uint32)PerfLog::Tunable("jit_rop_hi", 0xFFFFFFFF);
		if (!s_rejectOps.empty() && range.startAddress >= s_ropLo && range.startAddress < s_ropHi)
		{
			for (uint32 a = range.startAddress; a < range.startAddress + range.length; a += 4)
			{
				const uint32 op = memory_readU32(a);
				const uint32 primary = op >> 26;
				if (primary != 59 && primary != 63 && primary != 4)
					continue;
				const uint32 ext5 = (op >> 1) & 0x1F;
				const uint32 key = primary * 1000 + ((ext5 & 0x10) ? ext5 : ((op >> 1) & 0x3FF));
				if (std::find(s_rejectOps.begin(), s_rejectOps.end(), key) != s_rejectOps.end())
				{
					PerfLog::JitFailure(range.startAddress, range.length, "jit_rop");
					return nullptr;
				}
			}
		}
		static const uint32 s_reject = (uint32)PerfLog::Tunable("jit_reject", 0);
		static const uint32 s_rejectLo = (uint32)PerfLog::Tunable("jit_reject_lo", 0);
		static const uint32 s_rejectHi = (uint32)PerfLog::Tunable("jit_reject_hi", 0xFFFFFFFF);
		if (s_reject != 0 && range.startAddress >= s_rejectLo && range.startAddress < s_rejectHi)
		{
			uint32 classes = 128;
			for (uint32 a = range.startAddress; a < range.startAddress + range.length; a += 4)
			{
				const uint32 op = memory_readU32(a);
				const uint32 primary = op >> 26, ext = (op >> 1) & 0x3FF;
				if (primary == 59 || primary == 63)
					classes |= 1;
				else if (primary == 4 || primary == 56 || primary == 57 || primary == 60 || primary == 61)
					classes |= 2;
				else if (primary >= 48 && primary <= 55)
					classes |= 4;
				else if (primary == 7)
					classes |= 8;
				else if (primary == 8 || primary == 12 || primary == 13)
					classes |= 16;
				else if (primary == 20 || primary == 21 || primary == 23)
					classes |= 32;
				else if (primary == 19 && ext != 16 && ext != 528 && ext != 50 && ext != 150)
					classes |= 64;
				else if (primary == 31)
				{
					switch (ext & 0x1FF) // OE variants share the low 9 bits
					{
					case 235: case 75: case 11: case 491: case 459: classes |= 8; break;
					case 10: case 138: case 202: case 234: case 8: case 136: case 200: case 232: classes |= 16; break;
					default: break;
					}
					switch (ext)
					{
					case 24: case 536: case 792: case 824: classes |= 32; break;
					case 19: case 144: case 512: classes |= 64; break;
					case 535: case 567: case 599: case 631: case 663: case 695: case 727: case 759: case 983: classes |= 4; break;
					default: break;
					}
				}
			}
			if (classes & s_reject)
			{
				PerfLog::JitFailure(range.startAddress, range.length, "jit_reject");
				return nullptr;
			}
		}
	}
	uint32 codeGenRangeStart;
	uint32 codeGenRangeSize = 0;
	coreinit::OSGetCodegenVirtAddrRangeInternal(codeGenRangeStart, codeGenRangeSize);
	if (codeGenRangeSize != 0)
	{
		if (range.startAddress >= codeGenRangeStart && range.startAddress < (codeGenRangeStart + codeGenRangeSize))
		{
			if (coreinit::codeGenShouldAvoid())
			{
				PerfLog::JitFailure(range.startAddress, range.length, "codegen-area");
				return nullptr;
			}
		}
	}

	PPCRecFunction_t* ppcRecFunc = new PPCRecFunction_t();
	ppcRecFunc->ppcAddress = range.startAddress;
	ppcRecFunc->ppcSize = range.length;

#if PPCREC_LOG_RECOMPILATION_RESULTS
	BenchmarkTimer bt;
	bt.Start();
#endif

	// generate intermediate code
	ppcImlGenContext_t ppcImlGenContext = { 0 };
	ppcImlGenContext.debug_entryPPCAddress = range.startAddress;
	ppcImlGenContext.inlineCalls = inlineCalls;
	extern thread_local uint32 g_recompilerUnsupportedAddress, g_recompilerUnsupportedOpcode;
	g_recompilerUnsupportedAddress = 0;
	g_recompilerUnsupportedOpcode = 0;
	bool compiledSuccessfully = PPCRecompiler_generateIntermediateCode(ppcImlGenContext, ppcRecFunc, entryAddresses, boundaryTracker);
	if (compiledSuccessfully == false)
	{
		if (g_recompilerUnsupportedAddress != 0)
			PerfLog::JitFailure(range.startAddress, range.length, fmt::format("frontend op={:08x}@{:08x}", g_recompilerUnsupportedOpcode, g_recompilerUnsupportedAddress).c_str());
		else
			PerfLog::JitFailure(range.startAddress, range.length, "frontend");
		delete ppcRecFunc;
		return nullptr;
	}

	uint32 ppcRecLowerAddr = LaunchSettings::GetPPCRecLowerAddr();
	uint32 ppcRecUpperAddr = LaunchSettings::GetPPCRecUpperAddr();

	if (ppcRecLowerAddr != 0 && ppcRecUpperAddr != 0)
	{
		if (ppcRecFunc->ppcAddress < ppcRecLowerAddr || ppcRecFunc->ppcAddress > ppcRecUpperAddr)
		{
			delete ppcRecFunc;
			return nullptr;
		}
	}

	// apply passes
	if (!PPCRecompiler_ApplyIMLPasses(ppcImlGenContext))
	{
		PerfLog::JitFailure(range.startAddress, range.length, "iml-passes");
		delete ppcRecFunc;
		return nullptr;
	}

	// diagnostics: perf/tuning.txt dump_ppc=<address, decimal> logs the PPC words and the final IML of the function starting there
	static const uint32 s_dumpPPC = (uint32)PerfLog::Tunable("dump_ppc", 0);
	if (s_dumpPPC != 0 && range.startAddress == s_dumpPPC)
	{
		std::string words;
		for (uint32 a = range.startAddress; a < range.startAddress + range.length; a += 4)
			words += fmt::format("{:08x} ", memory_readU32(a));
		ecdLog_log(LogType::Force, "dump_ppc {:08x} len {}: {}", range.startAddress, range.length, words);
		IMLDebug_Dump(&ppcImlGenContext);
		ecdLog_log(LogType::Force, "dump_ppc end");
	}

	bool aarch64GenerationSuccess = PPCRecompiler_generateAArch64Code(ppcRecFunc, &ppcImlGenContext);
	if (aarch64GenerationSuccess == false)
	{
		PerfLog::JitFailure(range.startAddress, range.length, "backend");
		return nullptr;
	}
	if (ActiveSettings::DumpRecompilerFunctionsEnabled())
	{
		FileStream* fs = FileStream::createFile2(ActiveSettings::GetUserDataPath(fmt::format("dump/recompiler/ppc_{:08x}.bin", ppcRecFunc->ppcAddress)));
		if (fs)
		{
			fs->writeData(ppcRecFunc->x86Code, ppcRecFunc->x86Size);
			delete fs;
		}
	}

	PerfLog::JitFunction(ppcRecFunc->ppcAddress, ppcRecFunc->ppcSize, ppcRecFunc->x86Code, (uint32)ppcRecFunc->x86Size);

	// collect list of PPC-->x64 entry points
	entryPointsOut.clear();
	for(IMLSegment* imlSegment : ppcImlGenContext.segmentList2)
	{
		if (imlSegment->isEnterable == false)
			continue;

		uint32 ppcEnterOffset = imlSegment->enterPPCAddress;
		uint32 x64Offset = imlSegment->x64Offset;

		entryPointsOut.emplace_back(ppcEnterOffset, x64Offset);
	}

#if PPCREC_LOG_RECOMPILATION_RESULTS
	bt.Stop();
	uint32 codeHash = 0;
	for (uint32 i = 0; i < ppcRecFunc->x86Size; i++)
	{
		codeHash = _rotr(codeHash, 3);
		codeHash += ((uint8*)ppcRecFunc->x86Code)[i];
	}
	ecdLog_log(LogType::Force, "[Recompiler] PPC 0x{:08x} -> x64: 0x{:x} Took {:.4}ms | Size {:04x} CodeHash {:08x}", (uint32)ppcRecFunc->ppcAddress, (uint64)(uintptr_t)ppcRecFunc->x86Code, bt.GetElapsedMilliseconds(), ppcRecFunc->x86Size, codeHash);
#endif

	return ppcRecFunc;
}

// homes: the host registers that hold a guest register at all times
static bool PPCRecompiler_NativeRegisterAllocatorPass(ppcImlGenContext_t& ppcImlGenContext, uint32& homes)
{
	IMLRegisterAllocatorParameters raParam;

	for (auto& it : ppcImlGenContext.mappedRegs)
		raParam.regIdToName.try_emplace(it.second.GetRegID(), it.first);

	raParam.hasHome.assign((size_t)ppcImlGenContext.GetMaxRegId() + 1, false);
	homes = 0;
	for (auto& it : ppcImlGenContext.mappedRegs)
	{
		if (const sint32 home = PPCRecompilerAArch64_homeOf(it.first); home >= 0)
		{
			raParam.homes.emplace_back(it.second.GetRegID(), IMLArchAArch64::PHYSREG_GPR_BASE + home);
			raParam.hasHome[it.second.GetRegID()] = true;
		}
	}
	for (IMLName name = PPCREC_NAME_R0; name < PPCREC_NAME_R0 + 32; name++)
	{
		if (const sint32 home = PPCRecompilerAArch64_homeOf(name); home >= 0)
			homes |= 1u << home;
	}
	if (const sint32 home = PPCRecompilerAArch64_homeOf(PPCREC_NAME_SPR0 + SPR_LR); home >= 0)
		homes |= 1u << home;

	auto& gprPhysPool = raParam.GetPhysRegPool(IMLRegFormat::I64);
	for (auto i = IMLArchAArch64::PHYSREG_GPR_BASE; i < IMLArchAArch64::PHYSREG_GPR_BASE + IMLArchAArch64::PHYSREG_GPR_COUNT; i++)
	{
		if (i == IMLArchAArch64::PHYSREG_GPR_BASE + 18)
			continue; // Skip reserved platform register
		if (i == IMLArchAArch64::PHYSREG_GPR_CYCLES && PPCRecompilerAArch64_cyclesInRegister())
			continue; // holds remainingCycles
		if (homes >> (i - IMLArchAArch64::PHYSREG_GPR_BASE) & 1)
			continue;
		gprPhysPool.SetAvailable(i);
	}

	auto& fprPhysPool = raParam.GetPhysRegPool(IMLRegFormat::F64);
	for (auto i = IMLArchAArch64::PHYSREG_FPR_BASE; i < IMLArchAArch64::PHYSREG_FPR_BASE + IMLArchAArch64::PHYSREG_FPR_COUNT; i++)
		fprPhysPool.SetAvailable(i);

	return IMLRegisterAllocator_AllocateRegisters(&ppcImlGenContext, raParam);
}

bool PPCRecompiler_ApplyIMLPasses(ppcImlGenContext_t& ppcImlGenContext)
{
	// isolate entry points from function flow (enterable segments must not be the target of any other segment)
	// this simplifies logic during register allocation
	PPCRecompilerIML_isolateEnterableSegments(&ppcImlGenContext);

	IMLOptimizer_ExpandCRReads(ppcImlGenContext);

	// merge certain float load+store patterns
	if (!IMLSingles_IsOn())
		IMLOptimizer_OptimizeDirectFloatCopies(&ppcImlGenContext);
	// delay byte swapping for certain load+store patterns
	IMLOptimizer_OptimizeDirectIntegerCopies(&ppcImlGenContext);

	if (IMLSingles_IsOn())
	{
		IMLOptimizer_KeepSingles(ppcImlGenContext); // leaves copies which nobody reads to the next pass
		static const bool s_copies = PerfLog::Tunable("jit_raw_copies", 1) != 0;
		if (s_copies)
			IMLOptimizer_CopySinglesAsTheyAre(ppcImlGenContext);
	}
	IMLOptimizer_StandardOptimizationPass(ppcImlGenContext);

	if (!IMLSingles_IsOn())
		IMLOptimizer_OptimizeSinglePrecisionStores(ppcImlGenContext);

	static const bool s_orderAtomics = PerfLog::Tunable("guest_barriers", 1) == 1; // 2: only where the game asks for it
	if (s_orderAtomics && ppcImlGenContext.hasAtomics)
		IMLOptimizer_OrderSharedAccesses(ppcImlGenContext);

	IMLOptimizer_MarkBranchCompares(ppcImlGenContext);

	uint32 homes;
	if (!PPCRecompiler_NativeRegisterAllocatorPass(ppcImlGenContext, homes))
		return false;

	static const bool s_reuse = PerfLog::Tunable("jit_reuse", 1) != 0;
	if (s_reuse)
		IMLOptimizer_ReuseRegisters(ppcImlGenContext, homes);

	static const bool s_joinCycles = PerfLog::Tunable("jit_join_cycles", 1) != 0;
	if (s_joinCycles)
		IMLOptimizer_JoinCycleCounts(ppcImlGenContext);

	static const bool s_guestPairs = PerfLog::Tunable("jit_guest_pairs", 1) != 0;
	if (s_guestPairs)
		IMLOptimizer_PairGuestAccesses(ppcImlGenContext);

	static const bool s_pairs = PerfLog::Tunable("jit_pairs", 1) != 0;
	if (s_pairs)
		IMLOptimizer_PairStateAccesses(ppcImlGenContext);

	return true;
}

static const void* EmuCoreD_TranslatedCodeOf(uint32 address);

bool PPCRecompiler_makeRecompiledFunctionActive(uint32 initialEntryPoint, PPCFunctionBoundaryTracker::PPCRange_t& range, PPCRecFunction_t* ppcRecFunc, std::vector<std::pair<MPTR, uint32>>& entryPoints, const PPCRecompilerJobScope& job)
{
	// update jump table
	s_ppcRecompilerState.recompilerSpinlock.lock();

	// check if the initial entrypoint is still flagged for recompilation
	// its possible that the range has been invalidated during the time it took to translate the function
	if (ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[initialEntryPoint / 4] != PPCRecompiler_leaveRecompilerCode_visited)
	{
		s_ppcRecompilerState.recompilerSpinlock.unlock();
		return false;
	}

	// check if the current range got invalidated during the time it took to recompile it
	bool isInvalidated = false;
	for (auto& invRange : s_ppcRecompilerState.invalidationRanges)
	{
		if (invRange.serial <= job.Serial())
			continue;
		MPTR rStartAddr = invRange.startAddress;
		MPTR rEndAddr = rStartAddr + invRange.size;
		for (auto& recFuncRange : ppcRecFunc->list_ranges)
		{
			if (recFuncRange.ppcAddress < (rEndAddr) && (recFuncRange.ppcAddress + recFuncRange.ppcSize) > rStartAddr)
			{
				isInvalidated = true;
				break;
			}
		}
	}
	if (isInvalidated)
	{
		s_ppcRecompilerState.recompilerSpinlock.unlock();
		return false;
	}

	// update jump table and remember which entries we updated
	ecd_assert_debug(ppcRecFunc->jumpTableEntries.empty());
	for (auto& itr : entryPoints)
	{
		ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[itr.first / 4] = (PPCREC_JUMP_ENTRY)((uint8*)ppcRecFunc->x86Code + itr.second);
		ppcRecFunc->jumpTableEntries.emplace_back(itr.first, ((uint8*)ppcRecFunc->x86Code + itr.second));
		EmuCoreDLinks::EntrySet(itr.first, (uint8*)ppcRecFunc->x86Code + itr.second);
	}
	EmuCoreDLinks::Activate(ppcRecFunc->x86Code, EmuCoreD_TranslatedCodeOf);

	// due to inlining, some entrypoints can get optimized away
	// therefore we reset all addresses that are still marked as visited (but not recompiled)
	// we dont remove the points from the queue but any address thats not marked as visited won't get recompiled
	// if they are reachable, the interpreter will queue them again
	for (uint32 v = range.startAddress; v < (range.startAddress + range.length); v += 4)
	{
		auto funcPtr = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[v / 4];
		if (funcPtr == PPCRecompiler_leaveRecompilerCode_visited && !job.IsAwaited(v))
			ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[v / 4] = PPCRecompiler_leaveRecompilerCode_unvisited;
	}

	// register ranges
	for (auto& r : ppcRecFunc->list_ranges)
	{
		r.storedRange = s_ppcRecompilerState.functionStorage.storeRange(ppcRecFunc, r.ppcAddress, r.ppcAddress + r.ppcSize);
	}
	s_ppcRecompilerState.recompilerSpinlock.unlock();
	return true;
}

// false when it failed, or when another thread takes care of the address
bool PPCRecompiler_recompileAtAddress(uint32 address)
{
	ecd_assert_debug(ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[address / 4] == PPCRecompiler_leaveRecompilerCode_visited);

	PPCRecompilerMemory::Scope memory;
	PPCRecompilerJobScope job;
	// get size
	PPCFunctionBoundaryTracker funcBoundaries;
	funcBoundaries.trackStartPoint(address);
	// get range that encompasses address
	PPCFunctionBoundaryTracker::PPCRange_t range;
	if (funcBoundaries.getRangeForAddress(address, range) == false)
	{
		ecd_assert_debug(false);
	}

	// Functions that chain into each other through tail calls are tracked as one function of hundreds of ranges.
	// The IML passes are far from linear in the number of segments (332 KB of PPC code in 473 ranges took over
	// 30 s per translation on a Snapdragon 865, and every entry point translated all of it again), so past this
	// size only the range that holds the address is translated and the other ranges are reached as far jumps.
	static const uint32 s_maxFunctionBytes = (uint32)PerfLog::Tunable("jit_max_function_kb", 48) * 1024;
	if (funcBoundaries.GetTotalSize() > s_maxFunctionBytes)
	{
		funcBoundaries.RestrictToRangeOf(address);
		funcBoundaries.RestrictToWindow(address, s_maxFunctionBytes);
		funcBoundaries.getRangeForAddress(address, range);
	}

	// collect all currently known entry points for this range
	s_ppcRecompilerState.recompilerSpinlock.lock();
	if (!job.Claim(range.startAddress, range.startAddress + range.length, address))
	{
		s_ppcRecompilerState.recompilerSpinlock.unlock();
		return false;
	}
	if (EmuCoreD_TranslatedCodeOf(address)) // by another thread, until a moment ago
	{
		s_ppcRecompilerState.recompilerSpinlock.unlock();
		return false;
	}
	// that thread may also have taken the mark away
	ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[address / 4] = PPCRecompiler_leaveRecompilerCode_visited;
	std::set<uint32> entryAddresses;
	entryAddresses.emplace(address);
	std::vector<uint32> askedFor; // the game got there
	// Entry points of an earlier translation of this range (an address in the jump table that points
	// into recompiled code) stay entry points, otherwise the new translation drops them and the next
	// jump there queues yet another full recompilation. The same goes for those that still wait in the queue.
	for (uint32 v = range.startAddress; v < range.startAddress + range.length; v += 4)
	{
		PPCREC_JUMP_ENTRY e = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[v / 4];
		if (e == PPCRecompiler_leaveRecompilerCode_unvisited)
			continue;
		entryAddresses.emplace(v);
		if (e == PPCRecompiler_leaveRecompilerCode_visited)
			askedFor.push_back(v);
	}
	s_ppcRecompilerState.recompilerSpinlock.unlock();
	// MACRO_BL leaves the function and the callee returns through the jump table, so the instruction
	// after every call is an entry point. Without this, each call site found later recompiles the whole
	// function again, which for functions of thousands of instructions keeps the recompiler busy for minutes.
	// Nothing returns after a call that is translated in place.
	bool inlinesCalls = false;
	for (uint32 v = range.startAddress; v + 4 < range.startAddress + range.length; v += 4)
	{
		const uint32 opcode = memory_readU32(v);
		const uint32 primary = opcode >> 26;
		bool isCall = false;
		if (primary == 18 || primary == 16) // b(l), bc(l)
			isCall = (opcode & 1) != 0;
		else if (primary == 19) // bclrl, bcctrl
		{
			const uint32 xo = (opcode >> 1) & 0x3FF;
			isCall = (xo == 16 || xo == 528) && (opcode & 1) != 0;
		}
		if (PPCFunctionBoundaryTracker::PPCRange_t callee; isCall && PPCRecompiler_GetInlineCallee(v, callee))
			inlinesCalls = true;
		else if (isCall)
			entryAddresses.emplace(v + 4);
	}

	std::vector<std::pair<MPTR, uint32>> functionEntryPoints;
	PPCRecFunction_t* func = PPCRecompiler_recompileFunction(range, entryAddresses, functionEntryPoints, funcBoundaries, true);
	if (!func && inlinesCalls) // an instruction of a called function may be what the recompiler does not know
		func = PPCRecompiler_recompileFunction(range, entryAddresses, functionEntryPoints, funcBoundaries, false);
	if (!func)
		return false; // recompilation failed
	if (!PPCRecompiler_makeRecompiledFunctionActive(address, range, func, functionEntryPoints, job))
		return false;
	PPCRecompilerAhead::Remember(askedFor);
	return true;
}

// for PPCRecompilerAhead: nobody else translates these from now on, and a function sees all of its entry points at once
void PPCRecompiler_markForTranslation(std::span<const uint32> addresses)
{
	std::lock_guard lock(s_ppcRecompilerState.recompilerSpinlock);
	for (uint32 address : addresses)
	{
		if (auto& entry = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[address / 4]; entry == PPCRecompiler_leaveRecompilerCode_unvisited)
			entry = PPCRecompiler_leaveRecompilerCode_visited;
	}
}

// true when that made a function
bool PPCRecompiler_translateMarked(uint32 address)
{
	if (ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[address / 4] != PPCRecompiler_leaveRecompilerCode_visited)
		return false; // translated together with another entry point
	return PPCRecompiler_recompileAtAddress(address);
}

static void PPCRecompiler_thread()
{
	SetThreadName("PPCRecompiler");
	{
		uint64 mask = (uint64)PerfLog::Tunable("cpu_mask_jit", 0);
		const sint64 sbOverride = PerfLog::Tunable("save_battery", -1);
		const bool saveBattery = sbOverride < 0 ? GetConfig().save_battery.GetValue() : sbOverride != 0;
		if (mask == 0 && saveBattery && PerfLog::Tunable("save_battery_no_prime", 1) != 0)
			mask = GetSaveBatteryCoreMask();
		if (mask && PinCurrentThreadToCpuMask(mask))
			ecdLog_log(LogType::Force, "PPCRecompiler: pinned to CPU mask {:#x}", mask);
	}
#if PPCREC_FORCE_SYNCHRONOUS_COMPILATION
	return;
#endif

	while (true)
	{
		const uint32 seenWork = s_ppcRecompilerState.work.load();
		if (s_ppcRecompilerState.workerThreadStopSignal)
			break;
		// asynchronous recompilation:
		// 1) take address from queue
		// 2) check if address is still marked as visited
		// 3) if yes -> calculate size, gather all entry points, recompile and update jump table
		while (true)
		{
			s_ppcRecompilerState.recompilerSpinlock.lock();
			if (s_ppcRecompilerState.targetQueue.empty())
			{
				s_ppcRecompilerState.recompilerSpinlock.unlock();
				break;
			}
			auto enterAddress = s_ppcRecompilerState.targetQueue.front();
			s_ppcRecompilerState.targetQueue.pop();

			auto funcPtr = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[enterAddress / 4];
			if (funcPtr != PPCRecompiler_leaveRecompilerCode_visited)
			{
				// only recompile functions if marked as visited
				s_ppcRecompilerState.recompilerSpinlock.unlock();
				continue;
			}
			s_ppcRecompilerState.recompilerSpinlock.unlock();

			PPCRecompiler_recompileAtAddress(enterAddress);
			if(s_ppcRecompilerState.workerThreadStopSignal)
				break;
		}
		PPCRecompilerAhead::SaveIfDue();
		s_ppcRecompilerState.work.wait(seenWork);
	}
}

#define PPC_REC_ALLOC_BLOCK_SIZE	(4*1024*1024) // 4MB

constexpr uint32 PPCRecompiler_GetNumAddressSpaceBlocks()
{
    return (MEMORY_CODEAREA_ADDR + MEMORY_CODEAREA_SIZE + PPC_REC_ALLOC_BLOCK_SIZE - 1) / PPC_REC_ALLOC_BLOCK_SIZE;
}

std::bitset<PPCRecompiler_GetNumAddressSpaceBlocks()> ppcRecompiler_reservedBlockMask;

static const void* EmuCoreD_TranslatedCodeOf(uint32 address)
{
	const uint32 block = address / PPC_REC_ALLOC_BLOCK_SIZE;
	if ((address & 3) != 0 || block >= ppcRecompiler_reservedBlockMask.size() || !ppcRecompiler_reservedBlockMask[block])
		return nullptr;
	const PPCREC_JUMP_ENTRY entry = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[address / 4];
	return entry == PPCRecompiler_leaveRecompilerCode_unvisited || entry == PPCRecompiler_leaveRecompilerCode_visited ? nullptr : (const void*)entry;
}

void PPCRecompiler_reserveLookupTableBlock(uint32 offset)
{
	uint32 blockIndex = offset / PPC_REC_ALLOC_BLOCK_SIZE;
	offset = blockIndex * PPC_REC_ALLOC_BLOCK_SIZE;

	if (ppcRecompiler_reservedBlockMask[blockIndex])
		return;
	ppcRecompiler_reservedBlockMask[blockIndex] = true;

	void* p = MemMapper::AllocateMemory(&(ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[offset/4]), (PPC_REC_ALLOC_BLOCK_SIZE/4)*sizeof(void*), MemMapper::PAGE_PERMISSION::P_RW, true);
	if( !p )
	{
		ecdLog_log(LogType::Force, "Failed to allocate memory for recompiler (0x{:08x})", offset);
		ecd_assert(false);
		return;
	}
	for(uint32 i=0; i<PPC_REC_ALLOC_BLOCK_SIZE/4; i++)
	{
		ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[offset/4+i] = PPCRecompiler_leaveRecompilerCode_unvisited;
	}
}

void PPCRecompiler_allocateRange(uint32 startAddress, uint32 size)
{
	if (ppcRecompilerInstanceData == nullptr)
		return;
	uint32 endAddress = (startAddress + size + PPC_REC_ALLOC_BLOCK_SIZE - 1) & ~(PPC_REC_ALLOC_BLOCK_SIZE-1);
	startAddress = (startAddress) & ~(PPC_REC_ALLOC_BLOCK_SIZE-1);
	startAddress = std::min(startAddress, (uint32)MEMORY_CODEAREA_ADDR + MEMORY_CODEAREA_SIZE);
	endAddress = std::min(endAddress, (uint32)MEMORY_CODEAREA_ADDR + MEMORY_CODEAREA_SIZE);
	for (uint32 i = startAddress; i < endAddress; i += PPC_REC_ALLOC_BLOCK_SIZE)
	{
		PPCRecompiler_reserveLookupTableBlock(i);
	}
}

extern "C" DLLEXPORT uintptr_t* PPCRecompiler_getJumpTableBase()
{
	if (ppcRecompilerInstanceData == nullptr)
		return nullptr;
	return (uintptr_t*)ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable;
}

void PPCRecompiler_deleteFunction(PPCRecFunction_t* func)
{
	ecd_assert_debug(s_ppcRecompilerState.recompilerSpinlock.is_locked());
	// unlink entrypoints from JumpTable
	for (auto& entrypoint : func->jumpTableEntries)
	{
		if (ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[entrypoint.ppcAddr / 4] == entrypoint.hostEntrypoint)
		{
			ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[entrypoint.ppcAddr / 4] = PPCRecompiler_leaveRecompilerCode_unvisited;
			EmuCoreDLinks::EntryRemoved(entrypoint.ppcAddr);
		}
	}
	EmuCoreDLinks::Removed(func->x86Code);
	// delete from storage
	for (auto& r : func->list_ranges)
	{
		if(r.storedRange)
			s_ppcRecompilerState.functionStorage.deleteRange(r.storedRange);
		r.storedRange = nullptr;
	}
	// todo - free x86 code
}

void PPCRecompiler_invalidateRange(uint32 startAddr, uint32 endAddr)
{
	if (!s_ppcRecompilerState.initialized)
		return;
	if (startAddr >= PPC_REC_CODE_AREA_SIZE)
		return;
	ecd_assert_debug(endAddr >= startAddr);

	s_ppcRecompilerState.recompilerSpinlock.lock();

	uint32 rStart;
	uint32 rEnd;
	PPCRecFunction_t* rFunc;
	// delete functions which intersect the invalidated range
	while (s_ppcRecompilerState.functionStorage.findFirstRange(startAddr, endAddr, rStart, rEnd, rFunc))
		PPCRecompiler_deleteFunction(rFunc);
	// add entry to invalidation queue, this is used to invalidate functions for which recompilation has already started
	s_ppcRecompilerState.invalidationRanges.push_back({startAddr, endAddr - startAddr, ++s_ppcRecompilerState.invalidationSerial});

	s_ppcRecompilerState.recompilerSpinlock.unlock();
}

void PPCRecompiler_initPlatform()
{

}

void PPCRecompiler_init()
{
	s_ppcRecompilerState.recompilerEnableCount = 0;
	if (ActiveSettings::GetCPUMode() == CPUMode::SinglecoreInterpreter)
	{
		ecdLog_log(LogType::Force, "Using singlecore interpreter");
		return;
	}
	if (LaunchSettings::ForceInterpreter() || LaunchSettings::ForceMultiCoreInterpreter())
	{
		ecdLog_log(LogType::Force, "Recompiler disabled. Command line --force-interpreter or force-multicore-interpreter was passed");
		return;
	}
	if (ppcRecompilerInstanceData)
	{
		MemMapper::FreeReservation(ppcRecompilerInstanceData, sizeof(PPCRecompilerInstanceData_t));
		ppcRecompilerInstanceData = nullptr;
	}
	ecdLog_logDebug(LogType::Force, "Reserving {}MB for recompiler instance data", (sint32)(sizeof(PPCRecompilerInstanceData_t) / 1024 / 1024));
	ppcRecompilerInstanceData = (PPCRecompilerInstanceData_t*)MemMapper::ReserveMemory(nullptr, sizeof(PPCRecompilerInstanceData_t), MemMapper::PAGE_PERMISSION::P_RW);
	MemMapper::AllocateMemory(&(ppcRecompilerInstanceData->_x64XMM_xorNegateMaskBottom), sizeof(PPCRecompilerInstanceData_t) - offsetof(PPCRecompilerInstanceData_t, _x64XMM_xorNegateMaskBottom), MemMapper::PAGE_PERMISSION::P_RW, true);
	PPCRecompilerAArch64Gen_generateRecompilerInterfaceFunctions();
    PPCRecompiler_allocateRange(0, 0x1000); // the first entry is used for fallback to interpreter
    PPCRecompiler_allocateRange(mmuRange_TRAMPOLINE_AREA.getBase(), mmuRange_TRAMPOLINE_AREA.getSize());
    PPCRecompiler_allocateRange(mmuRange_CODECAVE.getBase(), mmuRange_CODECAVE.getSize());

    PPCRecompiler_initPlatform();

	ecdLog_log(LogType::Force, "Recompiler initialized");

	s_ppcRecompilerState.initialized = true;
	s_ppcRecompilerState.recompilerEnableCount = 1; // enabled

	// launch recompilation thread
    s_ppcRecompilerState.workerThreadStopSignal = false;
	const uint32 cpus = std::thread::hardware_concurrency();
	const uint32 threads = std::clamp<uint32>((uint32)PerfLog::Tunable("jit_threads", cpus >= 8 ? 3 : cpus >= 6 ? 2 : 1), 1, 8);
	for (uint32 i = 0; i < threads; i++)
		s_ppcRecompilerState.workerThreads.emplace_back(PPCRecompiler_thread);
}

void PPCRecompiler_Shutdown()
{
    // shut down recompiler thread
    s_ppcRecompilerState.workerThreadStopSignal = true;
	s_ppcRecompilerState.work.fetch_add(1);
	s_ppcRecompilerState.work.notify_all();
	for (std::thread& thread : s_ppcRecompilerState.workerThreads)
		thread.join();
	s_ppcRecompilerState.workerThreads.clear();
    // clean up queues
    while(!s_ppcRecompilerState.targetQueue.empty())
        s_ppcRecompilerState.targetQueue.pop();
    s_ppcRecompilerState.invalidationRanges.clear();
    // clean range store
    s_ppcRecompilerState.functionStorage.clear();
    EmuCoreDLinks::Clear();
    // clean up memory
    uint32 numBlocks = PPCRecompiler_GetNumAddressSpaceBlocks();
    for(uint32 i=0; i<numBlocks; i++)
    {
        if(!ppcRecompiler_reservedBlockMask[i])
            continue;
        // deallocate
        uint64 offset = i * PPC_REC_ALLOC_BLOCK_SIZE;
        MemMapper::FreeMemory(&(ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[offset/4]), (PPC_REC_ALLOC_BLOCK_SIZE/4)*sizeof(void*), true);
        // mark as unmapped
        ppcRecompiler_reservedBlockMask[i] = false;
    }
	s_ppcRecompilerState.recompilerEnableCount = 0;
	s_ppcRecompilerState.initialized = false;
}

// For each Enable call, Disable needs to be called once and vice versa
void PPCRecompiler_Enable()
{
	if (s_ppcRecompilerState.initialized)
		s_ppcRecompilerState.recompilerEnableCount++;
}

void PPCRecompiler_Disable()
{
	if (s_ppcRecompilerState.initialized)
		s_ppcRecompilerState.recompilerEnableCount--;
}