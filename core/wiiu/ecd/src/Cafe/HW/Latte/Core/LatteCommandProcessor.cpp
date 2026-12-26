#include "Common/precompiled.h"
void EmuCoreD_ForgetFetchShader(MPTR address);
#include "bridge/QuickSave.h"
extern uint32 g_emucoredFirstDrawVertices;
#include "util/helpers/PerformanceHint.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "Cafe/OS/libs/gx2/GX2.h" // for write gatherer and special state. Get rid of dependency
#include "Cafe/OS/libs/gx2/GX2_Event.h" // for notification callbacks
#include "Cafe/HW/Latte/Renderer/Renderer.h"
#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/Core/LatteAsyncCommands.h"
#include "Cafe/HW/Latte/Core/LattePerformanceMonitor.h"
#include "Cafe/HW/Latte/Core/LatteIndices.h"
#include "Cafe/HW/Latte/Core/LatteBufferCache.h"
#include "Cafe/HW/Latte/Core/LattePM4.h"
#include "Cafe/HW/Latte/Core/LatteSurfaceCopy.h"

#include "Cafe/OS/libs/coreinit/coreinit_Time.h"
#include "Cafe/OS/libs/TCL/TCL.h" // TCL currently handles the GPU command ringbuffer

#include "Cafe/CafeSystem.h"

#include <boost/container/small_vector.hpp>
#include <sys/auxv.h>

void LatteCP_DebugPrintCmdBuffer(uint32be* bufferPtr, uint32 size);

#define CP_TIMER_RECHECK	1024

//#define LATTE_CP_LOGGING

typedef uint32be* LatteCMDPtr;
#define LatteReadCMD() ((uint32)*(cmd++))
#define LatteSkipCMD(_nWords) cmd += (_nWords)

void LatteThread_HandleOSScreen();

void LatteThread_Exit();

class DrawPassContext
{
	struct CmdQueuePos
	{
		CmdQueuePos(LatteCMDPtr current, LatteCMDPtr start, LatteCMDPtr end) : current(current), start(start), end(end) {};

		LatteCMDPtr current;
		LatteCMDPtr start;
		LatteCMDPtr end;
	};
public:
	bool isWithinDrawPass() const
	{
		return m_drawPassActive;
	}

	void beginDrawPass()
	{
		m_drawPassActive = true;
		m_drawcallContext.isFirst = true;
		m_drawcallContext.vertexBufferDirtyMask = 0;
		m_drawcallContext.vsUniformBufferDirtyMask = 0;
		m_drawcallContext.psUniformBufferDirtyMask = 0;
		m_drawcallContext.gsUniformBufferDirtyMask = 0;
		m_drawcallContext.aluConstVSDirty = false;
		m_drawcallContext.aluConstPSDirty = false;
		LatteGuestWrites_Poll();
		g_renderer->draw_beginSequence();
	}

	void executeDraw(uint32 count, bool isAutoIndex, MPTR physIndices)
	{
		uint32 baseVertex = LatteGPUState.contextRegister[mmSQ_VTX_BASE_VTX_LOC];
		uint32 baseInstance = LatteGPUState.contextRegister[mmSQ_VTX_START_INST_LOC];
		uint32 numInstances = LatteGPUState.contextNew.VGT_DMA_NUM_INSTANCES.get_NUM_INSTANCES();

		if (!isAutoIndex)
		{
			ecd_assert_debug(physIndices != MPTR_NULL);
			if (physIndices == MPTR_NULL)
				return;
			auto indexType = LatteGPUState.contextNew.VGT_DMA_INDEX_TYPE.get_INDEX_TYPE();
			g_renderer->draw_execute(baseVertex, baseInstance, numInstances, count, physIndices, indexType, m_drawcallContext);
		}
		else
		{
			g_renderer->draw_execute(baseVertex, baseInstance, numInstances, count, MPTR_NULL, Latte::LATTE_VGT_DMA_INDEX_TYPE::E_INDEX_TYPE::AUTO, m_drawcallContext);
		}
		performanceMonitor.cycle[performanceMonitor.cycleIndex].drawCallCounter++;
		if (!m_drawcallContext.isFirst)
			performanceMonitor.cycle[performanceMonitor.cycleIndex].fastDrawCallCounter++;
		m_drawcallContext.isFirst = false;
		m_drawcallContext.vertexBufferDirtyMask = 0;
		m_drawcallContext.vsUniformBufferDirtyMask = 0;
		m_drawcallContext.psUniformBufferDirtyMask = 0;
		m_drawcallContext.gsUniformBufferDirtyMask = 0;
		m_drawcallContext.aluConstVSDirty = false;
		m_drawcallContext.aluConstPSDirty = false;
	}

	void endDrawPass()
	{
		g_renderer->draw_endSequence();
		m_drawPassActive = false;
		// diagnostics: perf/tuning.txt streamout_sync=1 copies streamout results to guest memory right after each draw sequence
		static const bool s_streamoutSync = PerfLog::Tunable("streamout_sync", 0) != 0;
		if (s_streamoutSync)
			LatteGuestWrites_Drain();
	}

	void MarkVertexBufferDirty(uint32 index)
	{
		m_drawcallContext.vertexBufferDirtyMask |= (1<<index);
	}

	void MarkVSAluConstantsDirty()
	{
		m_drawcallContext.aluConstVSDirty = true;
	}

	void MarkPSAluConstantsDirty()
	{
		m_drawcallContext.aluConstPSDirty = true;
	}

	void MarkVSUniformBufferDirty(uint32 index)
	{
		m_drawcallContext.vsUniformBufferDirtyMask |= (1 << index);
	}

	void MarkPSUniformBufferDirty(uint32 index)
	{
		m_drawcallContext.psUniformBufferDirtyMask |= (1 << index);
	}

	void MarkGSUniformBufferDirty(uint32 index)
	{
		m_drawcallContext.gsUniformBufferDirtyMask |= (1 << index);
	}

	// command buffer processing position
	void PushCurrentCommandQueuePos(LatteCMDPtr current, LatteCMDPtr start, LatteCMDPtr end)
	{
		m_queuePosStack.emplace_back(current, start, end);
	}

	bool PopCurrentCommandQueuePos(LatteCMDPtr& current, LatteCMDPtr& start, LatteCMDPtr& end)
	{
		if (m_queuePosStack.empty())
			return false;
		const auto& it = m_queuePosStack.back();
		current = it.current;
		start = it.start;
		end = it.end;
		m_queuePosStack.pop_back();
		return true;
	}

private:
	bool m_drawPassActive{ false };
	LatteDrawcallContext m_drawcallContext{};
	boost::container::static_vector<CmdQueuePos, 4> m_queuePosStack;
};

void LatteCP_processCommandBuffer(DrawPassContext& drawPassCtx);

// hang dumps (LattePerfLog freeze event): what the command processor is blocked on, written only around waits
static std::atomic<uint32> s_cpWaitKind{0}; // 0 none, 1 WAIT_REG_MEM, 2 MEM_SEMAPHORE wait, 3 HLE wait for flip
static std::atomic<uint32> s_cpWaitAddr{0}, s_cpWaitValue{0}, s_cpWaitMask{0}, s_cpWaitOp{0};
static std::atomic<uint64> s_cpCmdBuffers{0};

std::string LatteCP_DescribeWait()
{
	const uint32 kind = s_cpWaitKind.load();
	std::string s = fmt::format("command buffers processed {}, ", s_cpCmdBuffers.load());
	if (kind == 1)
	{
		const uint32 addr = s_cpWaitAddr.load();
		const uint32 cur = _swapEndianU32(*(uint32*)memory_getPointerFromPhysicalOffset(addr));
		s += fmt::format("waiting in WAIT_REG_MEM: phys {:08x} op {} (1 <, 2 <=, 3 ==, 4 !=, 5 >=, 6 >) value {:08x} mask {:08x}, memory now {:08x}",
			addr, s_cpWaitOp.load(), s_cpWaitValue.load(), s_cpWaitMask.load(), cur);
	}
	else if (kind == 2)
		s += fmt::format("waiting in MEM_SEMAPHORE: phys {:08x}", s_cpWaitAddr.load());
	else if (kind == 3)
		s += "waiting for a flip";
	else
		s += "not in a wait";
	return s;
}

// called whenever the GPU runs out of commands or hits a wait condition (semaphores, HLE waits)
void LatteCP_signalEnterWait()
{
	// based on the assumption that games won't do a rugpull and swap out buffer data in the middle of an uninterrupted sequence of drawcalls,
	// we only flush caches when the GPU goes idle or has to wait for any operation
	LatteIndices_invalidateAll();
}

/*
* Read a U32 from the command buffer
* If no data is available then wait in a busy loop
*/
uint32 LatteTiming_GetMicrosecondsUntilNextVSync(uint32 maxUs);

uint32 LatteCP_readU32Deprc()
{
	// spin for a few rounds (new commands usually follow quickly), then sleep until woken by new commands,
	// another job or the next vsync. Spinning all the time kept a fast host core busy and read the clock
	// on every round (expensive where the kernel traps counter reads)
	static const uint32 kSpinRoundsBeforeSleep = (uint32)PerfLog::Tunable("gpu_spin_rounds", 32); // 0: never sleep
	static const uint32 kMaxSleepUs = (uint32)PerfLog::Tunable("gpu_max_sleep_us", 1000);
	uint32 idleRounds = 0;
	uint64 idleSince = 0; // ADPF hint session: time without commands is idle time of the GPU thread
	// no display list active
	while (true)
	{
		uint32 cmdWord;
		if ( TCL::TCLGPUReadRBWord(cmdWord) )
		{
			if (idleSince)
				PerfHint::AddIdleNs(PerfHint::Role::Gpu, PerfHint::NowNs() - idleSince);
			return cmdWord;
		}
		if (!idleSince)
			idleSince = PerfHint::NowNs();

		const uint32 wakeToken = TCL::TCLGPUWakeToken(); // taken before checking the work sources, so no wake-up is lost
		g_renderer->NotifyLatteCommandProcessorIdle(); // let the renderer know in case it wants to flush any commands
		performanceMonitor.gpuTime_idleTime.beginMeasuring();
		// no command data available, spin in a busy loop for a bit then check again
		for (sint32 busy = 0; busy < 80; busy++)
		{
			_mm_pause();
		}
		LatteThread_HandleOSScreen(); // check if new frame was presented via OSScreen API

		if ( TCL::TCLGPUReadRBWord(cmdWord) )
		{
			PerfHint::AddIdleNs(PerfHint::Role::Gpu, PerfHint::NowNs() - idleSince);
			return cmdWord;
		}
		if (Latte_GetStopSignal())
			LatteThread_Exit();

		// still no command data available, do some other tasks
		LatteTiming_HandleTimedVsync();
		LatteAsyncCommands_checkAndExecute();
		LatteGuestWrites_Poll(true);
		if (g_emucoredQuickSaveWaits.load(std::memory_order_relaxed)) [[unlikely]]
		{
			LatteGuestWrites_Drain();
			EmuCoreD_QuickSaveStep();
		}
		// ECD: occlusion query results reach the guest as soon as the GPU is done with them, not only on the next
		// (virtual) vsync. A title that waits on GX2QueryGetOcclusionResult after each query otherwise loses up to a
		// vsync per query: Splinter Cell Blacklist runs 3 per frame and was locked at 20 fps. perf/tuning.txt idle_query_poll=0 turns this off
		static const bool s_idleQueryPoll = PerfLog::Tunable("idle_query_poll", 1) != 0;
		if (s_idleQueryPoll && LatteQuery_HasPendingGX2Queries())
			LatteQuery_UpdateFinishedQueries();
		if (kSpinRoundsBeforeSleep == 0 || ++idleRounds < kSpinRoundsBeforeSleep)
			std::this_thread::yield();
		else
			TCL::TCLGPUWaitForWork(wakeToken, LatteTiming_GetMicrosecondsUntilNextVSync(g_guestWritesWaiting ? 50 : kMaxSleepUs));
		performanceMonitor.gpuTime_idleTime.endMeasuring();
	}
	UNREACHABLE;
}

template<uint32 readU32()>
void LatteCP_skipWords(uint32 wordsToSkip)
{
	while (wordsToSkip)
	{
		readU32();
		wordsToSkip--;
	}
}

LatteCMDPtr LatteCP_itSurfaceSync(LatteCMDPtr cmd)
{
	Latte::E_COHER_CNTL invalidationFlags = static_cast<Latte::E_COHER_CNTL>(LatteReadCMD());
	uint32 size = LatteReadCMD() << 8;
	MPTR addressPhys = LatteReadCMD() << 8;
	uint32 pollInterval = LatteReadCMD();

	// let the renderer know about colorbuffer invalidation
	if (static_cast<uint32>(invalidationFlags & (Latte::E_COHER_CNTL::CB_ACTION_ENA | Latte::E_COHER_CNTL::CB_ALL_DEST_BASE_ENA)) != 0)
		g_renderer->SurfaceSync(invalidationFlags, addressPhys, size);

	if (addressPhys == MPTR_NULL || size == 0xFFFFFFFF)
		return cmd; // block global invalidations because they are too expensive

	// uniform invalidation needs both TC_ACTION_ENA and SH_ACTION_ENA?
	if (HAS_FLAG(invalidationFlags, Latte::E_COHER_CNTL::TC_ACTION_ENA))
	{
		// invalidate uniform or attribute buffer
		LatteBufferCache_invalidate(addressPhys, size);
	}
	// texture invalidation
	if (HAS_FLAG(invalidationFlags, Latte::E_COHER_CNTL::TC_ACTION_ENA))
		LatteTexture_Invalidate(addressPhys, size);
	if (HAS_FLAG(invalidationFlags, Latte::E_COHER_CNTL::SH_ACTION_ENA))
		EmuCoreD_ForgetFetchShader(addressPhys);
	return cmd;
}

// called from TCL command queue. Executes a memory command buffer
void LatteCP_itIndirectBufferDepr(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 3);
	uint32 physicalAddress = LatteReadCMD();
	uint32 physicalAddressHigh = LatteReadCMD(); // unused
	uint32 sizeInU32s = LatteReadCMD();

#ifdef LATTE_CP_LOGGING
	if (GetAsyncKeyState('A'))
		LatteCP_DebugPrintCmdBuffer(MEMPTR<uint32be>(physicalAddress), displayListSize);
#endif

	if (GX2::GX2Command_CpEvents()) [[unlikely]]
		GX2::GX2Command_NoteGpuEvent('i', memory_physicalToVirtual(physicalAddress), sizeInU32s * 4);
	if (sizeInU32s > 0)
	{
		DrawPassContext drawPassCtx;
		uint32be* buf = MEMPTR<uint32be>(physicalAddress).GetPtr();
		drawPassCtx.PushCurrentCommandQueuePos(buf, buf, buf + sizeInU32s);

		LatteCP_processCommandBuffer(drawPassCtx);
		if (drawPassCtx.isWithinDrawPass())
			drawPassCtx.endDrawPass();
	}
}

// pushes the command buffer to the stack
void LatteCP_itIndirectBuffer(LatteCMDPtr cmd, uint32 nWords, DrawPassContext& drawPassCtx)
{
	ecd_assert_debug(nWords == 3);
	uint32 physicalAddress = LatteReadCMD();
	uint32 physicalAddressHigh = LatteReadCMD(); // unused
	uint32 sizeInDWords = LatteReadCMD();
	if (GX2::GX2Command_CpEvents()) [[unlikely]]
		GX2::GX2Command_NoteGpuEvent('n', memory_physicalToVirtual(physicalAddress), sizeInDWords * 4);
	if (sizeInDWords > 0)
	{
		uint32 displayListSize = sizeInDWords * 4;
		uint32be* buf = MEMPTR<uint32be>(physicalAddress).GetPtr();
		drawPassCtx.PushCurrentCommandQueuePos(buf, buf, buf + sizeInDWords);
	}
}

// diagnostics: perf/tuning.txt gpuw_lo=<decimal guest address> gpuw_size=<bytes> logs every GPU packet that writes guest memory in that range
static void LatteCP_logGpuWrite(const char* what, MPTR physAddr, uint32 size, uint64 value)
{
	static const uint32 s_lo = (uint32)PerfLog::Tunable("gpuw_lo", 0);
	static const uint32 s_hi = s_lo + (uint32)PerfLog::Tunable("gpuw_size", 0);
	static uint32 s_left = 400;
	if (s_hi == s_lo || s_left == 0)
		return;
	MPTR vaddr = memory_physicalToVirtual(physAddr);
	if (vaddr >= s_hi || vaddr + size <= s_lo)
		return;
	s_left--;
	ecdLog_log(LogType::Force, "GPUWrite {} [{:08x}] size {} value {:x} drawcall {}", what, vaddr, size, value, LatteGPUState.drawCallCounter);
}

LatteCMDPtr LatteCP_itStreamoutBufferUpdate(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 5);
	uint32 updateControl = LatteReadCMD();
	uint32 physicalAddressWrite = LatteReadCMD();
	uint32 ukn1 = LatteReadCMD();
	uint32 physicalAddressRead = LatteReadCMD();
	uint32 ukn3 = LatteReadCMD();

	// updateControl: bit 0 = store the current offset (BUFFER_FILLED_SIZE) to physicalAddressWrite,
	// bits 1-2 = where the new offset comes from: 0 the fourth word of the packet (GX2 resets with 0, Injustice sends the
	// position of each mesh in a shared buffer), 1 keep the internal offset, 2 load it from the address in the fourth word
	// (GX2SetStreamOutContext restoring a context saved by GX2SaveStreamOutContext), 3 no change.
	// The packet offset and VGT_STRMOUT_BUFFER_OFFSET count DWORDs; the filled size stored to and loaded from memory
	// counts bytes (titles read it on the CPU to know how much the GPU wrote)
	const bool storeOffset = (updateControl & 1) != 0;
	uint32 mode = (updateControl >> 1) & 3;
	uint32 soIndex = (updateControl >> 8) & 3;
	uint32& bufferOffsetReg = LatteGPUState.contextRegister[mmVGT_STRMOUT_BUFFER_OFFSET_0 + 4 * soIndex];
	if (storeOffset || mode == 3) // mode 3 without the store bit is not emitted by GX2, it was treated as a store before
	{
		// store current offset to memory
		LatteGuestWrites_Write(LatteGuestWrites::Kind::Bytes, physicalAddressWrite, 4, _swapEndianU32(bufferOffsetReg << 2));
		LatteCP_logGpuWrite("StrmoutUpdate", physicalAddressWrite, 4, bufferOffsetReg << 2);
	}
	if (mode == 0)
	{
		// offset from the packet
		bufferOffsetReg = physicalAddressRead;
	}
	else if (mode == 2)
	{
		// continue where a saved context left off
		LatteGuestWrites_DrainFor(physicalAddressRead, 4);
		MPTR virtualAddress = memory_physicalToVirtual(physicalAddressRead);
		bufferOffsetReg = memory_readU32(virtualAddress) >> 2;
		ecdLog_logOnce(LogType::Force, "Latte: streamout offset restored from memory (first: buffer {} offset {})", soIndex, bufferOffsetReg);
	}
	return cmd;
}

// set once the title sends loop constants (SQ_LOOP_CONST: trip count in bits 0-11); until then loops stay unbounded
bool g_latteLoopConstSeen = false;

template<uint32 registerBaseMode>
void LatteCP_itSetRegistersGeneric_handleSpecialRanges(uint32 registerStartIndex, uint32 registerEndIndex)
{
	if constexpr (registerBaseMode == IT_SET_CONTEXT_REG)
	{
		if (registerStartIndex <= mmSQ_VTX_SEMANTIC_CLEAR && registerEndIndex >= mmSQ_VTX_SEMANTIC_CLEAR)
		{
			for (uint32 i = 0; i < 32; i++)
			{
				LatteGPUState.contextRegister[mmSQ_VTX_SEMANTIC_0 + i] = 0xFF;
			}
		}
	}
}

template<uint32 TRegisterBase>
LatteCMDPtr LatteCP_itSetRegistersGeneric(LatteCMDPtr cmd, uint32 nWords)
{
	if (nWords == 0) [[unlikely]]
		return cmd;
	nWords--; // subtract the register offset field
	uint32 registerOffset = LatteReadCMD();
	uint32 registerIndex = TRegisterBase + registerOffset;
	if (registerOffset >= LATTE_MAX_REGISTER || registerIndex >= LATTE_MAX_REGISTER || nWords > LATTE_MAX_REGISTER - registerIndex) [[unlikely]]
	{
		ecdLog_logOnce(LogType::Force, "LatteCP: ignoring out-of-range register write (base {:04x}, offset {:08x}, count {})", TRegisterBase, registerOffset, nWords);
		return cmd + nWords;
	}
	uint32 registerStartIndex = registerIndex;
	uint32 registerEndIndex = registerStartIndex + nWords;
#ifdef ECD_DEBUG_ASSERT
	ecd_assert_debug((registerIndex + nWords) <= LATTE_MAX_REGISTER);
#endif
	uint32* __restrict outputReg = (uint32*)(LatteGPUState.contextRegister + registerIndex);
	if (LatteGPUState.contextControl0 == 0x80000077)
	{
		// state shadowing enabled
		uint32* __restrict shadowAddrs = LatteGPUState.contextRegisterShadowAddr + registerIndex;
		sint32 indexCounter = 0;
		while (nWords--)
		{
			uint32 dataWord = LatteReadCMD();
			MPTR regShadowAddr = shadowAddrs[indexCounter];
			if (regShadowAddr)
				*(uint32*)(memory_base + regShadowAddr) = _swapEndianU32(dataWord);
			outputReg[indexCounter] = dataWord;
			indexCounter++;
		}
	}
	else
	{
		// state shadowing disabled
		if (nWords == 1) // common case
		{
			*outputReg = LatteReadCMD();
		}
		else
		{
			sint32 i = 0;
			while (i < nWords)
			{
				outputReg[i] = cmd[i];
				i++;
			}
			cmd += nWords;
		}
	}
	// some register writes trigger special behavior
	LatteCP_itSetRegistersGeneric_handleSpecialRanges<TRegisterBase>(registerStartIndex, registerEndIndex);
	return cmd;
}

// similar to LatteCP_itSetRegistersGeneric, but calls a callback for every register range checked and returns true ONLY if any register value has actually changed (e.g. not updated to the same value as before)
template<uint32 TRegisterBase, typename TRegRangeCallback>
bool LatteCP_itSetRegistersGeneric2(LatteCMDPtr cmd, uint32 nWords, TRegRangeCallback cbRegRange)
{
	if (nWords == 0) [[unlikely]]
		return false;
	nWords--;
	const uint32 registerOffset = LatteReadCMD();
	const uint32 registerIndex = TRegisterBase + registerOffset;
	if (registerOffset >= LATTE_MAX_REGISTER || registerIndex >= LATTE_MAX_REGISTER || nWords > LATTE_MAX_REGISTER - registerIndex) [[unlikely]]
	{
		ecdLog_logOnce(LogType::Force, "LatteCP: ignoring out-of-range register write2 (base {:04x}, offset {:08x}, count {})", TRegisterBase, registerOffset, nWords);
		return false;
	}
	const uint32 registerStartIndex = registerIndex;
	const uint32 registerEndIndex = registerStartIndex + nWords - 1;
	ecd_assert_debug((registerIndex + nWords) <= LATTE_MAX_REGISTER);

	uint32* outputReg = (uint32*)(LatteGPUState.contextRegister + registerIndex);
	bool hasRegChange = false;
	if (LatteGPUState.contextControl0 == 0x80000077)
	{
		// state shadowing enabled
		uint32* shadowAddrs = LatteGPUState.contextRegisterShadowAddr + registerIndex;
		sint32 indexCounter = 0;
		while (nWords--)
		{
			uint32 dataWord = LatteReadCMD();
			MPTR regShadowAddr = shadowAddrs[indexCounter];
			if (regShadowAddr)
				*(uint32*)(memory_base + regShadowAddr) = _swapEndianU32(dataWord);
			hasRegChange |= (outputReg[indexCounter] != dataWord);
			outputReg[indexCounter] = dataWord;
			indexCounter++;
		}
	}
	else
	{
		// state shadowing disabled
		if (nWords == 1) // common case
		{
			uint32 v = LatteReadCMD();
			hasRegChange |= (*outputReg != v);
			*outputReg = v;
		}
		else
		{
			sint32 i = 0;
			while (i < nWords)
			{
				uint32 v = cmd[i];
				hasRegChange |= (outputReg[i] != v);
				outputReg[i] = v;
				i++;
			}
			cmd += nWords;
		}
	}
	// some register writes trigger special behavior
	LatteCP_itSetRegistersGeneric_handleSpecialRanges<TRegisterBase>(registerStartIndex, registerEndIndex);
	// callback
	cbRegRange(registerStartIndex, registerEndIndex, hasRegChange);
	return hasRegChange;
}

LatteCMDPtr LatteCP_itIndexType(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 1);
	LatteGPUState.contextNew.VGT_DMA_INDEX_TYPE.set_INDEX_TYPE((Latte::LATTE_VGT_DMA_INDEX_TYPE::E_INDEX_TYPE)LatteReadCMD());
	return cmd;
}

LatteCMDPtr LatteCP_itNumInstances(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 1);
	uint32 numInstances = LatteReadCMD();
	if (numInstances == 0)
		numInstances = 1;
	LatteGPUState.contextNew.VGT_DMA_NUM_INSTANCES.set_NUM_INSTANCES(numInstances);
	return cmd;
}

static bool LatteCP_waitConditionMet(uint32 compareOp, uint32 fenceMemValue, uint32 fenceValue)
{
	switch (compareOp)
	{
	case 0: return true; // ALWAYS
	case 1: return fenceMemValue < fenceValue; // LESS
	case 2: return fenceMemValue <= fenceValue; // LEQUAL
	case 3: return fenceMemValue == fenceValue; // EQUAL
	case 4: return fenceMemValue != fenceValue; // NOTEQUAL
	case 5: return fenceMemValue >= fenceValue; // GEQUAL
	case 6: return fenceMemValue > fenceValue; // GREATER
	default:
		ecdLog_logOnce(LogType::Force, "Latte: WAIT_MEM_OP_NEVER encountered");
		return true;
	}
}

// Stops this CPU until somebody writes to the cache line of <ptr>, or until the timer's event stream comes by (about every
// 100 us). Returns at once when the value is no longer <seen>. A write by the game is noticed as fast as by looking all
// the time, which kept the fastest CPU at full power: 0.8 of each second in Darksiders II
template<typename T>
static void LatteCP_restUntilWritten(const T* ptr, T seen)
{
	static_assert(sizeof(T) == 4 || sizeof(T) == 8);
	// without the event stream WFE could stop for much longer
	static const bool s_enabled = PerfLog::Tunable("cp_rest", 1) != 0 && (getauxval(AT_HWCAP) & (1ul << 2 /* HWCAP_EVTSTRM */)) != 0;
	if (!s_enabled)
		return;
	T value;
	if constexpr (sizeof(T) == 4)
		__asm__ volatile("ldaxr %w0, [%1]" : "=r"(value) : "r"(ptr) : "memory");
	else
		__asm__ volatile("ldaxr %x0, [%1]" : "=r"(value) : "r"(ptr) : "memory");
	if (value == seen)
		__asm__ volatile("wfe" ::: "memory");
	__asm__ volatile("clrex" ::: "memory");
}

// the last WAIT_REG_MEM on memory, while no packet after it has run yet
static struct
{
	bool pending{false};
	uint32 physAddr, value, mask, compareOp;
}s_cpLastWait;

static void LatteCP_waitForMemory(uint32 physAddr, uint32 fenceValue, uint32 fenceMask, uint32 compareOp)
{
	uint32* fencePtr = (uint32*)memory_getPointerFromPhysicalOffset(physAddr);
	if (LatteCP_waitConditionMet(compareOp, _swapEndianU32(*(volatile uint32*)fencePtr) & fenceMask, fenceValue))
	{
		if (GX2::GX2Command_CpEvents()) [[unlikely]]
			GX2::GX2Command_NoteGpuEvent(s_cpLastWait.pending ? 'r' : 'w', memory_physicalToVirtual(physAddr), _swapEndianU32(*fencePtr));
		return;
	}
	s_cpWaitAddr = physAddr; s_cpWaitValue = fenceValue; s_cpWaitMask = fenceMask; s_cpWaitOp = compareOp;
	s_cpWaitKind = 1;
	performanceMonitor.gpuTime_fenceTime.beginMeasuring();
	const auto fenceWaitStart = std::chrono::steady_clock::now();
	g_renderer->NotifyLatteCommandProcessorIdle();
	while (true)
	{
		const uint32 seen = *(volatile uint32*)fencePtr;
		if (LatteCP_waitConditionMet(compareOp, _swapEndianU32(seen) & fenceMask, fenceValue))
			break;
		// check if any GPU events happened
		LatteTiming_HandleTimedVsync();
		LatteAsyncCommands_checkAndExecute();
		// The CPU is given back when the wait is a long one; waking up from that takes some 0.1 ms. perf/tuning.txt
		// cp_sleep_after_us=0: never
		static const sint64 s_sleepAfterUs = PerfLog::Tunable("cp_sleep_after_us", 1000);
		if (s_sleepAfterUs > 0 && std::chrono::steady_clock::now() - fenceWaitStart > std::chrono::microseconds(s_sleepAfterUs))
		{
			g_renderer->NotifyLatteCommandProcessorIdle(); // it may have held something back for a short wait
			std::this_thread::sleep_for(std::chrono::microseconds(50));
		}
		else
			LatteCP_restUntilWritten(fencePtr, seen);
	}
	std::atomic_thread_fence(std::memory_order_acquire); // what the CPU wrote before the fence value is visible
	if (GX2::GX2Command_CpEvents()) [[unlikely]]
		GX2::GX2Command_NoteGpuEvent(s_cpLastWait.pending ? 'R' : 'W', memory_physicalToVirtual(physAddr), _swapEndianU32(*fencePtr));
	s_cpWaitKind = 0;
	performanceMonitor.gpuTime_fenceTime.endMeasuring();
	const uint64 fenceWaitNs = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - fenceWaitStart).count();
	PerfHint::AddIdleNs(PerfHint::Role::Gpu, fenceWaitNs); // waiting for the CPU side
	PerfLog::GuestWaited(PerfLog::GuestWait::CpFence, fenceWaitNs);
}

// Called before each packet that has an effect (entering an indirect buffer has none; a memory write calls it right before
// the store). A wait that passed counts as passed only once the next effect happens: on hardware the CP moves on within
// nanoseconds, here it may idle (renderer flush, sleep) or be preempted right after the wait, for example when the wait
// ends an indirect buffer and the ring is empty. Titles infer from timestamps around a wait that the GPU is stopped at
// it: Watch Dogs streamout jobs clear the flag, see "timestamp before the wait written, the one after not" for 10 us and
// then fill the slot behind the wait. If the CP had passed the wait already, it ran the slot while it was being filled
// and the job's display list was lost (the job thread waited forever). Checking the wait again here is the same as the
// CP reaching the wait later, which is valid timing since nothing after it has run.
// bookkeeping: the write is the driver's own (TCL retire marker after each submission, GX2 read pointer), not a sign of
// progress the title uses, so the wait stays open and is checked again before the next effect
static inline void LatteCP_recheckLastWait(bool bookkeeping = false)
{
	if (!s_cpLastWait.pending) [[likely]]
		return;
	LatteCP_waitForMemory(s_cpLastWait.physAddr, s_cpLastWait.value, s_cpLastWait.mask, s_cpLastWait.compareOp);
	if (!bookkeeping)
		s_cpLastWait.pending = false;
}

LatteCMDPtr LatteCP_itWaitRegMem(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 6);
	uint32 word0 = LatteReadCMD();
	uint32 word1 = LatteReadCMD();
	uint32 word2 = LatteReadCMD();
	uint32 word3 = LatteReadCMD();
	uint32 word4 = LatteReadCMD();
	uint32 word5 = LatteReadCMD();
	LatteGuestWrites_Drain(); // the CPU may be waiting for streamout results before it writes the value, and titles infer from the timestamps around a wait where the GPU stands

	uint32 compareOp = (word0) & 7;
	uint32 physAddr = word1 & ~3;
	uint32 fenceValue = word3;
	uint32 fenceMask = word4;

	LatteCP_signalEnterWait();
	if ((word0 & 0x10) != 0)
	{
		// wait for memory address
		LatteCP_waitForMemory(physAddr, fenceValue, fenceMask, compareOp);
		s_cpLastWait.physAddr = physAddr; s_cpLastWait.value = fenceValue; s_cpLastWait.mask = fenceMask; s_cpLastWait.compareOp = compareOp;
		s_cpLastWait.pending = true;
	}
	else
	{
		// wait for register
		debugBreakpoint();
	}
	return cmd;
}

LatteCMDPtr LatteCP_itMemWrite(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 4);
	uint32 word0 = LatteReadCMD();
	uint32 word1 = LatteReadCMD();
	uint32 word2 = LatteReadCMD();
	uint32 word3 = LatteReadCMD();

	MPTR valuePhysAddr = (word0 & ~3);
	if (valuePhysAddr == 0)
	{
		ecdLog_log(LogType::Force, "GPU: Invalid itMemWrite to null pointer");
		return cmd;
	}
	LatteCP_recheckLastWait(valuePhysAddr == GX2::GX2Command_ReadPointerPhysAddress()); // right before the write, see LatteCP_recheckLastWait
	LatteCP_logGpuWrite("MemWrite", valuePhysAddr, word1 == 0x40000 ? 4 : 8, ((uint64)word3 << 32) | word2);
	if (GX2::GX2Command_CpEvents()) [[unlikely]]
		GX2::GX2Command_NoteGpuEvent('m', memory_physicalToVirtual(valuePhysAddr), word2);

	if (word1 == 0x40000)
	{
		// write U32
		LatteGuestWrites_Write(LatteGuestWrites::Kind::Bytes, valuePhysAddr, 4, _swapEndianU32(word2));
	}
	else if (word1 == 0x00000)
	{
		// write U64
		// note: The U32s are swapped here, but needs verification. Also, it seems like the two U32 halves are written independently and the U64 as a whole is not atomic -> investiagte
		LatteGuestWrites_Write(LatteGuestWrites::Kind::Bytes, valuePhysAddr, 8, _swapEndianU64(((uint64)word2 << 32) | word3));
	}
	else if (word1 == 0x20000)
	{
		// write U64 (little endian)
		LatteGuestWrites_Write(LatteGuestWrites::Kind::Bytes, valuePhysAddr, 8, ((uint64)word3 << 32) | word2);
	}
	else
		ecd_assert_unimplemented();
	return cmd;
}

LatteCMDPtr LatteCP_itEventWriteEOP(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 5);
	uint32 word0 = LatteReadCMD();
	uint32 word1 = LatteReadCMD();
	uint32 word2 = LatteReadCMD();
	uint32 word3 = LatteReadCMD(); // value low bits
	uint32 word4 = LatteReadCMD(); // value high bits

	ecd_assert_debug(word2 == 0x40000000 || word2 == 0x42000000);
	LatteCP_recheckLastWait(true); // GX2 only emits this as the TCL retire marker
	if (word0 == 0x504 && (word2&0x40000000)) // todo - figure out the flags
	{
		const uint64 val = ((uint64)word4 << 32) | word3;
		LatteGuestWrites_Write(LatteGuestWrites::Kind::RetireMarker, word1, 8, _swapEndianU64(val)); // tells TCL about it, too
		LatteCP_logGpuWrite("EOP", word1, 8, val);
	}
	else
	{	ecd_assert_unimplemented();
	}
	bool triggerInterrupt = (word2 & 0x2000000) != 0;
	if (triggerInterrupt)
	{
		// todo - timestamp interrupt
	}
	return cmd;
}

LatteCMDPtr LatteCP_itMemSemaphore(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 2);
	MPTR semaphorePhysicalAddress = LatteReadCMD();
	uint32 semaphoreControl = LatteReadCMD();
	uint8 SEM_SIGNAL = (semaphoreControl >> 29) & 7;

	LatteGuestWrites_Drain();
	std::atomic<uint64le>* semaphoreData = _rawPtrToAtomic((uint64le*)memory_getPointerFromPhysicalOffset(semaphorePhysicalAddress));
	static_assert(sizeof(std::atomic<uint64le>) == sizeof(uint64le));

	if (SEM_SIGNAL == 6)
	{
		// signal
		semaphoreData->fetch_add(1);
	}
	else if(SEM_SIGNAL == 7)
	{
		// wait
		LatteCP_signalEnterWait();
		s_cpWaitAddr = semaphorePhysicalAddress;
		s_cpWaitKind = 2;
		size_t loopCount = 0;
		while (true)
		{
			uint64le oldVal = semaphoreData->load();
			if (oldVal == 0)
			{
				loopCount++;
				if (loopCount > 2000)
					std::this_thread::yield();
				LatteCP_restUntilWritten((const uint64*)semaphoreData, (uint64)0);
				continue;
			}
			if (semaphoreData->compare_exchange_strong(oldVal, oldVal - 1))
				break;
		}
		s_cpWaitKind = 0;
	}
	else
	{
		ecd_assert_debug(false);
	}
	return cmd;
}

LatteCMDPtr LatteCP_itContextControl(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 2);
	uint32 word0 = LatteReadCMD();
	uint32 word1 = LatteReadCMD();
	LatteGPUState.contextControl0 = word0;
	LatteGPUState.contextControl1 = word1;
	return cmd;
}

LatteCMDPtr LatteCP_itLoadReg(LatteCMDPtr cmd, uint32 nWords, uint32 regBase)
{
	if (nWords < 2 || (nWords & 1) != 0)
	{
		ecdLog_logDebug(LogType::Force, "itLoadReg: Invalid nWords value");
		return cmd;
	}
	MPTR physAddressRegArea = LatteReadCMD();
	uint32 waitForIdle = LatteReadCMD();
	uint32 loadEntries = (nWords - 2) / 2;
	uint32 regShadowMemAddr = physAddressRegArea;
	LatteGuestWrites_Drain();
	for (uint32 i = 0; i < loadEntries; i++)
	{
		uint32 regOffset = LatteReadCMD();
		uint32 regCount = LatteReadCMD();
		ecd_assert_debug(regCount != 0);
		uint32 regAddr = regBase + regOffset;
		for (uint32 f = 0; f < regCount; f++)
		{
			LatteGPUState.contextRegisterShadowAddr[regAddr] = regShadowMemAddr;
			LatteGPUState.contextRegister[regAddr] = memory_read<uint32>(regShadowMemAddr);
			regAddr++;
			regShadowMemAddr += 4;
		}
	}
	return cmd;
}

bool conditionalRenderActive = false;

LatteCMDPtr LatteCP_itSetPredication(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 2);
	MPTR physQueryInfo = LatteReadCMD();
	uint32 flags = LatteReadCMD();

	uint32 queryTypeFlag = (flags >> 13) & 7;
	uint32 pixelsMustPassFlag = (flags >> 31) & 1;
	uint32 dontWaitFlag = (flags >> 1) & 19;

	if (queryTypeFlag == 0)
	{
		// disable conditional render
		if (conditionalRenderActive == false)
			debug_printf("conditionalRenderActive already inactive\n");
		conditionalRenderActive = false;
	}
	else
	{
		// enable conditonal render
		if (conditionalRenderActive == true)
			debug_printf("conditionalRenderActive already active\n");
		conditionalRenderActive = true;
	}
	return cmd;
}

LatteCMDPtr LatteCP_itDrawIndex2(LatteCMDPtr cmd, uint32 nWords, DrawPassContext& drawPassCtx)
{
	ecd_assert_debug(nWords == 5);
	uint32 ukn1 = LatteReadCMD();
	MPTR physIndices = LatteReadCMD();
	uint32 ukn2 = LatteReadCMD();
	uint32 count = LatteReadCMD();
	uint32 ukn3 = LatteReadCMD();

	LatteGPUState.currentDrawCallTick = LatteGPU_GetTick();
	LatteGuestWrites_DrainFor(physIndices, count * 4);
	drawPassCtx.executeDraw(count, false, physIndices);
	return cmd;
}

LatteCMDPtr LatteCP_itDrawIndexAuto(LatteCMDPtr cmd, uint32 nWords, DrawPassContext& drawPassCtx)
{
	ecd_assert_debug(nWords == 2);
	uint32 count = LatteReadCMD();
	uint32 ukn = LatteReadCMD();
	LatteGPUState.currentDrawCallTick = LatteGPU_GetTick();
	// todo - better way to identify compute drawcalls
	auto& sqConfig = LatteGPUState.contextNew.SQ_CONFIG;
	if (sqConfig.get_PS_PRIO() == 0 && sqConfig.get_VS_PRIO() == 1 && sqConfig.get_GS_PRIO() == 2 && sqConfig.get_ES_PRIO() == 3)
	{
		uint32 vsProgramCode = ((LatteGPUState.contextRegister[mmSQ_PGM_START_ES] & 0xFFFFFF) << 8);
		uint32 vsProgramSize = LatteGPUState.contextRegister[mmSQ_PGM_START_ES + 1] << 3;
		ecdLog_logDebug(LogType::Force, "Compute {} {:08x} {:08x} (unsupported)", count, vsProgramCode, vsProgramSize);
		ecdLog_logOnce(LogType::Force, "Latte: compute drawcalls are not supported, skipped (first: count {} program {:08x} size {})", count, vsProgramCode, vsProgramSize);
	}
	else
	{
		drawPassCtx.executeDraw(count, true, MPTR_NULL);
	}
	return cmd;
}

MPTR _tempIndexArrayMPTR = MPTR_NULL;

LatteCMDPtr LatteCP_itDrawImmediate(LatteCMDPtr cmd, uint32 nWords, DrawPassContext& drawPassCtx)
{
	ecd_assert(nWords >= 2);
	uint32 count = LatteReadCMD();
	uint32 ukn1 = LatteReadCMD();
	// reserve array for index data	
	if (_tempIndexArrayMPTR == MPTR_NULL)
		_tempIndexArrayMPTR = coreinit_allocFromSysArea(0x4000 * sizeof(uint32), 0x4);
	LatteGPUState.currentDrawCallTick = LatteGPU_GetTick();
	// calculate size of index data in packet and read indices
	uint32 numIndexU32s;
	auto indexType = LatteGPUState.contextNew.VGT_DMA_INDEX_TYPE.get_INDEX_TYPE();
	if (indexType == Latte::LATTE_VGT_DMA_INDEX_TYPE::E_INDEX_TYPE::U16_BE || indexType == Latte::LATTE_VGT_DMA_INDEX_TYPE::E_INDEX_TYPE::U16_LE)
	{
		// 16bit indices
		numIndexU32s = (count + 1) / 2;
		ecd_assert(count < 0x4000*2-1 && numIndexU32s <= nWords-2);
		memcpy(memory_getPointerFromVirtualOffset(_tempIndexArrayMPTR), cmd, numIndexU32s * sizeof(uint32));
		LatteSkipCMD(numIndexU32s);
		// swap pairs
		uint32* indexDataU32 = (uint32*)memory_getPointerFromVirtualOffset(_tempIndexArrayMPTR);
		for (uint32 i = 0; i < numIndexU32s; i++)
		{
			indexDataU32[i] = (indexDataU32[i] >> 16) | (indexDataU32[i] << 16);
		}
		LatteIndices_invalidate(memory_getPointerFromVirtualOffset(_tempIndexArrayMPTR), numIndexU32s * sizeof(uint32));
	}
	else if (indexType == Latte::LATTE_VGT_DMA_INDEX_TYPE::E_INDEX_TYPE::U32_BE || indexType == Latte::LATTE_VGT_DMA_INDEX_TYPE::E_INDEX_TYPE::U32_LE)
	{
		// 32bit indices
		numIndexU32s = count;
		ecd_assert(numIndexU32s < 0x4000 && numIndexU32s <= nWords-2);
		memcpy(memory_getPointerFromVirtualOffset(_tempIndexArrayMPTR), cmd, numIndexU32s * sizeof(uint32));
		LatteSkipCMD(numIndexU32s);
		LatteIndices_invalidate(memory_getPointerFromVirtualOffset(_tempIndexArrayMPTR), numIndexU32s * sizeof(uint32));
	}
	else
	{
		ecdLog_log(LogType::Force, "itDrawImmediate - Unsupported index type");
		return cmd;
	}
	drawPassCtx.executeDraw(count, false, _tempIndexArrayMPTR);
	return cmd;
}

LatteCMDPtr LatteCP_itHLESampleTimer(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 1);
	MPTR timerMPTR = (MPTR)LatteReadCMD();
	LatteGuestWrites_Write(LatteGuestWrites::Kind::Time, memory_virtualToPhysical(timerMPTR), 8, 0);
	return cmd;
}

LatteCMDPtr LatteCP_itHLESpecialState(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 2);
	uint32 stateId = LatteReadCMD();
	uint32 stateValue = LatteReadCMD();
	if (stateId > GX2_SPECIAL_STATE_COUNT)
	{
		ecd_assert_suspicious();
	}
	else
	{
		LatteGPUState.contextNew.GetSpecialStateValues()[stateId] = stateValue;
	}
	return cmd;
}

LatteCMDPtr LatteCP_itHLEBeginOcclusionQuery(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 1);
	MPTR queryMPTR = (MPTR)LatteReadCMD();
	LatteQuery_BeginOcclusionQuery(queryMPTR);
	return cmd;
}

LatteCMDPtr LatteCP_itHLEEndOcclusionQuery(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 1);
	MPTR queryMPTR = (MPTR)LatteReadCMD();
	LatteQuery_EndOcclusionQuery(queryMPTR);
	return cmd;
}

LatteCMDPtr LatteCP_itHLEBottomOfPipeCB(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 3);
	MPTR timestampMPTR = (uint32)LatteReadCMD();
	uint32 timestampHigh = (uint32)LatteReadCMD();
	uint32 timestampLow = (uint32)LatteReadCMD();
	uint64 timestamp = ((uint64)timestampHigh << 32ULL) | (uint64)timestampLow;
	LatteGuestWrites_Drain();
	// write timestamp
	*(uint32*)memory_getPointerFromPhysicalOffset(timestampMPTR) = _swapEndianU32((uint32)(timestamp >> 32));
	*(uint32*)memory_getPointerFromPhysicalOffset(timestampMPTR + 4) = _swapEndianU32((uint32)timestamp);
	// send event
	GX2::__GX2NotifyEvent(GX2::GX2CallbackEventType::TIMESTAMP_BOTTOM);
	return cmd;
}

// GPU-side handler for GX2CopySurface/GX2CopySurfaceEx and similar
LatteCMDPtr LatteCP_itHLECopySurfaceNew(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 4+9*2);
	// copy rect
	LatteSurfaceCopyRect copyRect;
	copyRect.x = LatteReadCMD();
	copyRect.y = LatteReadCMD();
	copyRect.width = LatteReadCMD();
	copyRect.height = LatteReadCMD();
	// src
	LatteSurfaceCopyParam src{};
	src.physDataAddr = LatteReadCMD();
	src.swizzle = LatteReadCMD();
	src.surfaceFormat = (Latte::E_GX2SURFFMT)LatteReadCMD();
	src.pitch = LatteReadCMD();
	src.heightInTexels = LatteReadCMD();
	src.sliceIndex = LatteReadCMD();
	src.dim = (Latte::E_DIM)LatteReadCMD();
	src.tilemode = (Latte::E_GX2TILEMODE)LatteReadCMD();
	src.aa = LatteReadCMD();
	// dst
	LatteSurfaceCopyParam dst{};
	dst.physDataAddr = LatteReadCMD();
	dst.swizzle = LatteReadCMD();
	dst.surfaceFormat = (Latte::E_GX2SURFFMT)LatteReadCMD();
	dst.pitch = LatteReadCMD();
	dst.heightInTexels = LatteReadCMD();
	dst.sliceIndex = LatteReadCMD();
	dst.dim = (Latte::E_DIM)LatteReadCMD();
	dst.tilemode = (Latte::E_GX2TILEMODE)LatteReadCMD();
	dst.aa = LatteReadCMD();

	LatteSurfaceCopy_copySurfaceNew(src, dst, copyRect);
	return cmd;
}

LatteCMDPtr LatteCP_itHLEClearColorDepthStencil(LatteCMDPtr cmd, uint32 nWords)
{
	ecd_assert_debug(nWords == 23);
	uint32 clearMask = LatteReadCMD(); // color (1), depth (2), stencil (4)
	// color buffer
	MPTR colorBufferMPTR = LatteReadCMD(); // physical address for color buffer
	Latte::E_GX2SURFFMT colorBufferFormat = (Latte::E_GX2SURFFMT)LatteReadCMD();
	Latte::E_HWTILEMODE colorBufferTilemode = (Latte::E_HWTILEMODE)LatteReadCMD();
	uint32 colorBufferWidth = LatteReadCMD();
	uint32 colorBufferHeight = LatteReadCMD();
	uint32 colorBufferPitch = LatteReadCMD();
	uint32 colorBufferViewFirstSlice = LatteReadCMD();
	uint32 colorBufferViewNumSlice = LatteReadCMD();
	// depth buffer
	MPTR depthBufferMPTR = LatteReadCMD(); // physical address for depth buffer
	Latte::E_GX2SURFFMT depthBufferFormat = (Latte::E_GX2SURFFMT)LatteReadCMD();
	Latte::E_HWTILEMODE depthBufferTileMode = (Latte::E_HWTILEMODE)LatteReadCMD();
	uint32 depthBufferWidth = LatteReadCMD();
	uint32 depthBufferHeight = LatteReadCMD();
	uint32 depthBufferPitch = LatteReadCMD();
	uint32 depthBufferViewFirstSlice = LatteReadCMD();
	uint32 depthBufferViewNumSlice = LatteReadCMD();

	float r = (float)LatteReadCMD() / 255.0f;
	float g = (float)LatteReadCMD() / 255.0f;
	float b = (float)LatteReadCMD() / 255.0f;
	float a = (float)LatteReadCMD() / 255.0f;

	float clearDepth;
	*(uint32*)&clearDepth = LatteReadCMD();
	uint32 clearStencil = LatteReadCMD();

	LatteRenderTarget_itHLEClearColorDepthStencil(
		clearMask, 
		colorBufferMPTR, colorBufferFormat, colorBufferTilemode, colorBufferWidth, colorBufferHeight, colorBufferPitch, colorBufferViewFirstSlice, colorBufferViewNumSlice,
		depthBufferMPTR, depthBufferFormat, depthBufferTileMode, depthBufferWidth, depthBufferHeight, depthBufferPitch, depthBufferViewFirstSlice, depthBufferViewNumSlice,
		r, g, b, a,
		clearDepth, clearStencil);
	return cmd;
}

LatteCMDPtr LatteCP_itHLERequestSwapBuffers(LatteCMDPtr cmd, uint32 nWords)
{
	catchOpenGLError();
	ecd_assert_debug(nWords == 1);
	MPTR reserved1 = LatteReadCMD();
	LatteGuestWrites_Drain();
	// request flip counter increase (will be increased on next flip)
	LatteGPUState.flipRequestCount.fetch_add(1);
	return cmd;
}

LatteCMDPtr LatteCP_itHLESwapScanBuffer(LatteCMDPtr cmd, uint32 nWords)
{
	catchOpenGLError();
	ecd_assert_debug(nWords == 1);
	MPTR reserved1 = LatteReadCMD(); // reserved
	LatteGuestWrites_Drain();
	LatteRenderTarget_itHLESwapScanBuffer();
	return cmd;
}

LatteCMDPtr LatteCP_itHLEWaitForFlip(LatteCMDPtr cmd, uint32 nWords)
{
	catchOpenGLError();
	ecd_assert_debug(nWords == 1);
	MPTR reserved1 = LatteReadCMD(); // reserved
	// wait for flip
	s_cpWaitKind = 3;
	uint32 currentFlipCount = LatteGPUState.flipCounter;
	while (true)
	{
		_mm_pause();
		if (currentFlipCount != LatteGPUState.flipCounter)
		{
			break;
		}
		// check if any GPU events happened
		LatteTiming_HandleTimedVsync();
		// the flip comes with a vsync, up to a whole frame away: sleep until shortly before it
		const uint32 untilVsync = LatteTiming_GetMicrosecondsUntilNextVSync(1000);
		if (untilVsync > 200)
			TCL::TCLGPUWaitForWork(TCL::TCLGPUWakeToken(), untilVsync - 150);
		else
			std::this_thread::yield();
	}
	s_cpWaitKind = 0;
	return cmd;
}

LatteCMDPtr LatteCP_itHLECopyColorBufferToScanBuffer(LatteCMDPtr cmd, uint32 nWords)
{
	MPTR colorBufferPtr = LatteReadCMD(); // physical address
	uint32 colorBufferWidth = LatteReadCMD();
	uint32 colorBufferHeight = LatteReadCMD();
	uint32 colorBufferPitch = LatteReadCMD();
	Latte::E_HWTILEMODE colorBufferTilemode = (Latte::E_HWTILEMODE)LatteReadCMD();
	uint32 colorBufferSwizzle = LatteReadCMD();
	uint32 colorBufferSliceIndex = LatteReadCMD();
	uint32 colorBufferFormat = LatteReadCMD();
	uint32 renderTarget = LatteReadCMD();

	LatteRenderTarget_itHLECopyColorBufferToScanBuffer(colorBufferPtr, colorBufferWidth, colorBufferHeight, colorBufferSliceIndex, colorBufferFormat, colorBufferPitch, colorBufferTilemode, colorBufferSwizzle, renderTarget);

	return cmd;
}

void LatteCP_dumpCommandBufferError(LatteCMDPtr cmdStart, LatteCMDPtr cmdEnd, LatteCMDPtr cmdError)
{
	ecdLog_log(LogType::Force, "Detected error in GPU command buffer");
	ecdLog_log(LogType::Force, "Dumping contents and info");
	ecdLog_log(LogType::Force, "Buffer 0x{0:08x} Size 0x{1:08x}", memory_getVirtualOffsetFromPointer(cmdStart), memory_getVirtualOffsetFromPointer(cmdEnd));
	ecdLog_log(LogType::Force, "Error at 0x{0:08x}", memory_getVirtualOffsetFromPointer(cmdError));
	for (LatteCMDPtr p = cmdStart; p < cmdEnd; p += 4)
	{
		if(cmdError >= p && cmdError < (p+4) )
			ecdLog_log(LogType::Force, "0x{0:08x}: {1:08x} {2:08x} {3:08x} {4:08x} <<<<<", memory_getVirtualOffsetFromPointer(p), p[0], p[1], p[2], p[3]);
		else
			ecdLog_log(LogType::Force, "0x{0:08x}: {1:08x} {2:08x} {3:08x} {4:08x}", memory_getVirtualOffsetFromPointer(p), p[0], p[1], p[2], p[3]);
	}
	ecdLog_waitForFlush();
	ecd_assert_debug(false);
}

// any drawcalls issued without changing textures, framebuffers, shader or other complex states can be done quickly without having to reinitialize the entire pipeline state
// we implement this optimization by having a specialized version of LatteCP_processCommandBuffer, called right after drawcalls, which only implements commands that dont interfere with fast drawing. Other commands will cause this function to return to the complex and generic parser
void LatteCP_processCommandBuffer_continuousDrawPass(DrawPassContext& drawPassCtx)
{
	ecd_assert_debug(drawPassCtx.isWithinDrawPass());
	// quit early if there are parameters set which are generally incompatible with fast drawing
	if (LatteGPUState.contextRegister[mmVGT_STRMOUT_EN] != 0)
	{
		drawPassCtx.endDrawPass();
		return;
	}
	// check for other special states?

	while (true)
	{
		LatteCMDPtr cmd, cmdStart, cmdEnd;
		if (!drawPassCtx.PopCurrentCommandQueuePos(cmd, cmdStart, cmdEnd))
		{
			drawPassCtx.endDrawPass();
			return;
		}

		while (cmd < cmdEnd)
		{
			LatteCMDPtr cmdBeforeCommand = cmd;
			uint32 itHeader = LatteReadCMD();
			uint32 itHeaderType = (itHeader >> 30) & 3;
			if (itHeaderType == 3)
			{
				uint32 itCode = (itHeader >> 8) & 0xFF;
				uint32 nWords = ((itHeader >> 16) & 0x3FFF) + 1;
				LatteCMDPtr cmdData = cmd;
				cmd += nWords;
				if (itCode != IT_INDIRECT_BUFFER_PRIV && itCode != IT_MEM_WRITE && itCode != IT_EVENT_WRITE_EOP)
					LatteCP_recheckLastWait();
				switch (itCode)
				{
				case IT_SET_RESOURCE: // attribute buffers, uniform buffers or texture units
				{
					LatteCP_itSetRegistersGeneric2<LATTE_REG_BASE_RESOURCE>(cmdData, nWords, [&drawPassCtx](uint32 registerStart, uint32 registerEnd, bool regValuesChanged)
						{
							if (!regValuesChanged)
								return;
							if ((registerStart >= Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS && registerStart < (Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + Latte::GPU_LIMITS::NUM_TEXTURES_PER_STAGE * 7)) ||
								(registerStart >= Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS && registerStart < (Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS + Latte::GPU_LIMITS::NUM_TEXTURES_PER_STAGE * 7)) ||
								(registerStart >= Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_GS && registerStart < (Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_GS + Latte::GPU_LIMITS::NUM_TEXTURES_PER_STAGE * 7)))
							{
								drawPassCtx.endDrawPass(); // texture updates end the current draw sequence
							}
							else if (registerStart >= mmSQ_VTX_ATTRIBUTE_BLOCK_START && registerEnd <= mmSQ_VTX_ATTRIBUTE_BLOCK_END)
							{
								uint32 bufferIndex = (registerStart - mmSQ_VTX_ATTRIBUTE_BLOCK_START) / 7;
								drawPassCtx.MarkVertexBufferDirty(bufferIndex);
							}
							else if (registerStart >= mmSQ_VTX_UNIFORM_BLOCK_START && registerEnd <= mmSQ_VTX_UNIFORM_BLOCK_END)
							{
								uint32 bufferIndex = (registerStart - mmSQ_VTX_UNIFORM_BLOCK_START) / 7;
								drawPassCtx.MarkVSUniformBufferDirty(bufferIndex);
							}
							else if (registerStart >= mmSQ_PS_UNIFORM_BLOCK_START && registerEnd <= mmSQ_PS_UNIFORM_BLOCK_END)
							{
								uint32 bufferIndex = (registerStart - mmSQ_PS_UNIFORM_BLOCK_START) / 7;
								drawPassCtx.MarkPSUniformBufferDirty(bufferIndex);
							}
							else if (registerStart >= mmSQ_GS_UNIFORM_BLOCK_START && registerEnd <= mmSQ_GS_UNIFORM_BLOCK_END)
							{
								uint32 bufferIndex = (registerStart - mmSQ_GS_UNIFORM_BLOCK_START) / 7;
								drawPassCtx.MarkGSUniformBufferDirty(bufferIndex);
							}
						});
					if (!drawPassCtx.isWithinDrawPass())
					{
						drawPassCtx.PushCurrentCommandQueuePos(cmd, cmdStart, cmdEnd);
						return;
					}
					break;
				}
				case IT_SET_ALU_CONST: // uniform register
				{
					LatteCP_itSetRegistersGeneric2<LATTE_REG_BASE_ALU_CONST>(cmdData, nWords, [&drawPassCtx](uint32 registerStart, uint32 registerEnd, bool regValuesChanged) {
						if (!regValuesChanged)
							return;
						if ( registerStart >= (mmSQ_ALU_CONSTANT0_0 + 0x400) )
							drawPassCtx.MarkVSAluConstantsDirty();
						else
							drawPassCtx.MarkPSAluConstantsDirty();
						// todo - we could further optimize by tracking the min/max range of modified ALU constants and only uploading the affected range. Possibly not worth it
					});
					break;
				}
				case IT_SET_CTL_CONST:
				{
					LatteCP_itSetRegistersGeneric<mmSQ_VTX_BASE_VTX_LOC>(cmdData, nWords);
					break;
				}
				case IT_SET_CONFIG_REG:
				{
					LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_CONFIG>(cmdData, nWords);
					break;
				}
				case IT_INDEX_TYPE:
				{
					LatteCP_itIndexType(cmdData, nWords);
					break;
				}
				case IT_NUM_INSTANCES:
				{
					LatteCP_itNumInstances(cmdData, nWords);
					break;
				}
				case IT_DRAW_INDEX_2:
				{
					LatteCP_itDrawIndex2(cmdData, nWords, drawPassCtx);
					break;
				}
				case IT_SET_CONTEXT_REG:
				{
					bool hasChanged = LatteCP_itSetRegistersGeneric2<LATTE_REG_BASE_CONTEXT>(cmdData, nWords, [](uint32 registerStart, uint32 registerEnd, bool regValuesChanged){});
					if (hasChanged)
					{
						drawPassCtx.endDrawPass();
						drawPassCtx.PushCurrentCommandQueuePos(cmd, cmdStart, cmdEnd);
						return;
					}
					break;
				}
				case IT_INDIRECT_BUFFER_PRIV:
				{
					drawPassCtx.PushCurrentCommandQueuePos(cmd, cmdStart, cmdEnd);
					LatteCP_itIndirectBuffer(cmdData, nWords, drawPassCtx);
					if (!drawPassCtx.PopCurrentCommandQueuePos(cmd, cmdStart, cmdEnd)) // switch to sub buffer
						ecd_assert_debug(false);
					break;
				}
				case IT_SET_SAMPLER:
				{
					bool hasChanged = LatteCP_itSetRegistersGeneric2<LATTE_REG_BASE_SAMPLER>(cmdData, nWords, [](uint32 registerStart, uint32 registerEnd, bool regValuesChanged){});
					if (hasChanged)
					{
						drawPassCtx.endDrawPass();
						drawPassCtx.PushCurrentCommandQueuePos(cmd, cmdStart, cmdEnd);
						return;
					}
					break;
				}
				default:
					// unallowed command for fast draw
					drawPassCtx.endDrawPass();
					drawPassCtx.PushCurrentCommandQueuePos(cmdBeforeCommand, cmdStart, cmdEnd);
					return;
				}
			}
			else if (itHeaderType == 2)
			{
				// filler packet
			}
			else
			{
				// unallowed command for fast draw
				drawPassCtx.endDrawPass();
				drawPassCtx.PushCurrentCommandQueuePos(cmdBeforeCommand, cmdStart, cmdEnd);
				return;
			}
		}
	}
	if (drawPassCtx.isWithinDrawPass())
		drawPassCtx.endDrawPass();
}

void LatteCP_processCommandBuffer(DrawPassContext& drawPassCtx)
{
	while (true)
	{
		LatteCMDPtr cmd, cmdStart, cmdEnd;
		if (!drawPassCtx.PopCurrentCommandQueuePos(cmd, cmdStart, cmdEnd))
			break;
		s_cpCmdBuffers.fetch_add(1, std::memory_order_relaxed);
		uint32 itHeader;
		while (cmd < cmdEnd)
		{
			itHeader = LatteReadCMD();
			uint32 itHeaderType = (itHeader >> 30) & 3;
			if (itHeaderType == 3)
			{
				uint32 itCode = (itHeader >> 8) & 0xFF;
				uint32 nWords = ((itHeader >> 16) & 0x3FFF) + 1;
				LatteCMDPtr cmdData = cmd;
				cmd += nWords;
				if (itCode != IT_INDIRECT_BUFFER_PRIV && itCode != IT_MEM_WRITE && itCode != IT_EVENT_WRITE_EOP)
					LatteCP_recheckLastWait();
				switch (itCode)
				{
				case IT_SET_CONTEXT_REG:
				case IT_SET_ALL_CONTEXTS:
				{
					LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_CONTEXT>(cmdData, nWords);
				}
				break;
				case IT_SET_RESOURCE:
				{
					LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_RESOURCE>(cmdData, nWords);
				}
				break;
				case IT_SET_ALU_CONST:
				{
					LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_ALU_CONST>(cmdData, nWords);
				}
				break;
				case IT_SET_CTL_CONST:
				{
					LatteCP_itSetRegistersGeneric<mmSQ_VTX_BASE_VTX_LOC>(cmdData, nWords);
				}
				break;
				case IT_SET_SAMPLER:
				{
					LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_SAMPLER>(cmdData, nWords);
				}
				break;
				case IT_SET_CONFIG_REG:
				{
					LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_CONFIG>(cmdData, nWords);
				}
				break;
				case IT_SET_LOOP_CONST:
				{
					LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_LOOP_CONST>(cmdData, nWords);
					g_latteLoopConstSeen = true;
				}
				break;
				case IT_SURFACE_SYNC:
				{
					LatteCP_itSurfaceSync(cmdData);
				}
				break;
				case IT_INDIRECT_BUFFER_PRIV:
				{
					drawPassCtx.PushCurrentCommandQueuePos(cmd, cmdStart, cmdEnd);
					LatteCP_itIndirectBuffer(cmdData, nWords, drawPassCtx);
					if (!drawPassCtx.PopCurrentCommandQueuePos(cmd, cmdStart, cmdEnd)) // switch to sub buffer
						ecd_assert_debug(false);
				}
				break;
				case IT_STRMOUT_BUFFER_UPDATE:
				{
					LatteCP_itStreamoutBufferUpdate(cmdData, nWords);
				}
				break;
				case IT_INDEX_TYPE:
				{
					LatteCP_itIndexType(cmdData, nWords);
				}
				break;
				case IT_NUM_INSTANCES:
				{
					LatteCP_itNumInstances(cmdData, nWords);
				}
				break;
				case IT_DRAW_INDEX_2:
				{
					g_emucoredFirstDrawVertices = (uint32)cmdData[3];
drawPassCtx.beginDrawPass();
					LatteCP_itDrawIndex2(cmdData, nWords, drawPassCtx);
					// enter fast draw mode
					drawPassCtx.PushCurrentCommandQueuePos(cmd, cmdStart, cmdEnd);
					LatteCP_processCommandBuffer_continuousDrawPass(drawPassCtx);
					ecd_assert_debug(!drawPassCtx.isWithinDrawPass());
					if (!drawPassCtx.PopCurrentCommandQueuePos(cmd, cmdStart, cmdEnd))
						return;
				}
				break;
				case IT_DRAW_INDEX_AUTO:
				{
					g_emucoredFirstDrawVertices = (uint32)cmdData[0];
drawPassCtx.beginDrawPass();
					//ecdLog_log(LogType::Force, "[CmdBuf] DrawIndexAuto");
					LatteCP_itDrawIndexAuto(cmdData, nWords, drawPassCtx);
					// enter fast draw mode
					drawPassCtx.PushCurrentCommandQueuePos(cmd, cmdStart, cmdEnd);
					LatteCP_processCommandBuffer_continuousDrawPass(drawPassCtx);
					ecd_assert_debug(!drawPassCtx.isWithinDrawPass());
					if (!drawPassCtx.PopCurrentCommandQueuePos(cmd, cmdStart, cmdEnd))
						return;
				}
				break;
				case IT_DRAW_INDEX_IMMD:
				{
					DrawPassContext drawPassCtx;
					g_emucoredFirstDrawVertices = (uint32)cmdData[0];
drawPassCtx.beginDrawPass();
					//ecdLog_log(LogType::Force, "[CmdBuf] DrawIndexImm");
					LatteCP_itDrawImmediate(cmdData, nWords, drawPassCtx);
					drawPassCtx.endDrawPass();
					break;
				}
				case IT_WAIT_REG_MEM:
				{
					LatteCP_itWaitRegMem(cmdData, nWords);
					LatteTiming_HandleTimedVsync();
					LatteAsyncCommands_checkAndExecute();
					break;
				}
				case IT_MEM_WRITE:
				{
					LatteCP_itMemWrite(cmdData, nWords);
					break;
				}
				case IT_CONTEXT_CONTROL:
				{
					LatteCP_itContextControl(cmdData, nWords);
					break;
				}
				case IT_MEM_SEMAPHORE:
				{
					LatteCP_itMemSemaphore(cmdData, nWords);
					break;
				}
				case IT_LOAD_CONFIG_REG:
				{
					LatteCP_itLoadReg(cmdData, nWords, LATTE_REG_BASE_CONFIG);
					break;
				}
				case IT_LOAD_CONTEXT_REG:
				{
					LatteCP_itLoadReg(cmdData, nWords, LATTE_REG_BASE_CONTEXT);
					break;
				}
				case IT_LOAD_ALU_CONST:
				{
					LatteCP_itLoadReg(cmdData, nWords, LATTE_REG_BASE_ALU_CONST);
					break;
				}
				case IT_LOAD_LOOP_CONST:
				{
					LatteCP_itLoadReg(cmdData, nWords, LATTE_REG_BASE_LOOP_CONST);
					break;
				}
				case IT_LOAD_RESOURCE:
				{
					LatteCP_itLoadReg(cmdData, nWords, LATTE_REG_BASE_RESOURCE);
					break;
				}
				case IT_LOAD_SAMPLER:
				{
					LatteCP_itLoadReg(cmdData, nWords, LATTE_REG_BASE_SAMPLER);
					break;
				}
				case IT_SET_PREDICATION:
				{
					LatteCP_itSetPredication(cmdData, nWords);
					break;
				}
				case IT_HLE_COPY_COLORBUFFER_TO_SCANBUFFER:
				{
					LatteCP_itHLECopyColorBufferToScanBuffer(cmdData, nWords);
					break;
				}
				case IT_HLE_TRIGGER_SCANBUFFER_SWAP:
				{
					LatteCP_signalEnterWait();
					LatteCP_itHLESwapScanBuffer(cmdData, nWords);
					break;
				}
				case IT_HLE_WAIT_FOR_FLIP:
				{
					LatteCP_signalEnterWait();
					LatteCP_itHLEWaitForFlip(cmdData, nWords);
					break;
				}
				case IT_HLE_REQUEST_SWAP_BUFFERS:
				{
					LatteCP_itHLERequestSwapBuffers(cmdData, nWords);
					break;
				}
				case IT_HLE_CLEAR_COLOR_DEPTH_STENCIL:
				{
					LatteCP_itHLEClearColorDepthStencil(cmdData, nWords);
					break;
				}
				case IT_HLE_COPY_SURFACE_NEW:
				{
					LatteCP_itHLECopySurfaceNew(cmdData, nWords);
					break;
				}
				case IT_HLE_SAMPLE_TIMER:
				{
					LatteCP_itHLESampleTimer(cmdData, nWords);
					break;
				}
				case IT_HLE_SPECIAL_STATE:
				{
					LatteCP_itHLESpecialState(cmdData, nWords);
					break;
				}
				case IT_HLE_BEGIN_OCCLUSION_QUERY:
				{
					LatteCP_itHLEBeginOcclusionQuery(cmdData, nWords);
					break;
				}
				case IT_HLE_END_OCCLUSION_QUERY:
				{
					LatteCP_itHLEEndOcclusionQuery(cmdData, nWords);
					break;
				}
				case IT_HLE_BOTTOM_OF_PIPE_CB:
				{
					LatteCP_itHLEBottomOfPipeCB(cmdData, nWords);
					break;
				}
				case IT_HLE_SYNC_ASYNC_OPERATIONS:
				{
					LatteTextureReadback_UpdateFinishedTransfers(true);
					LatteQuery_UpdateFinishedQueriesForceFinishAll();
					LatteGuestWrites_Drain();
					break;
				}
				default:
					debug_printf("Unhandled IT %02x\n", itCode);
					ecd_assert_debug(false);
					break;
				}
			}
			else if (itHeaderType == 2)
			{
				// filler packet
				// has no body
			}
			else if (itHeaderType == 0)
			{
				uint32 registerBase = (itHeader & 0xFFFF);
				uint32 registerCount = ((itHeader >> 16) & 0x3FFF) + 1;
				if (registerBase == 0x304A)
				{
					GX2::__GX2NotifyEvent(GX2::GX2CallbackEventType::TIMESTAMP_TOP);
					LatteSkipCMD(registerCount);
				}
				else if (registerBase == 0x304B)
				{
					LatteSkipCMD(registerCount);
				}
				else
				{
					LatteCP_dumpCommandBufferError(cmdStart, cmdEnd, cmd);
					ecd_assert_debug(false);
				}
			}
			else
			{
				debug_printf("invalid itHeaderType %08x\n", itHeaderType);
				LatteCP_dumpCommandBufferError(cmdStart, cmdEnd, cmd);
				ecd_assert_debug(false);
			}
		}
		ecd_assert_debug(cmd == cmdEnd);
	}
}

void LatteCP_ProcessRingbuffer()
{
	sint32 timerRecheck = 0; // estimates how much CP processing time has elapsed based on the executed commands, if the value exceeds CP_TIMER_RECHECK then _handleTimers() is called
	uint32be tmpBuffer[128];
	while (true)
	{
		uint32 itHeader = LatteCP_readU32Deprc();
		uint32 itHeaderType = (itHeader >> 30) & 3;
		if (itHeaderType == 3)
		{
			uint32 itCode = (itHeader >> 8) & 0xFF;
			uint32 nWords = ((itHeader >> 16) & 0x3FFF) + 1;
			ecd_assert(nWords < 128);
			for (sint32 i=0; i<nWords; i++)
			{
				uint32 word = LatteCP_readU32Deprc();
				tmpBuffer[i] = word;
			}
			LatteCMDPtr cmd = (LatteCMDPtr)tmpBuffer;
			if (itCode != IT_INDIRECT_BUFFER_PRIV && itCode != IT_MEM_WRITE && itCode != IT_EVENT_WRITE_EOP)
				LatteCP_recheckLastWait();
			switch (itCode)
			{
			case IT_SURFACE_SYNC:
			{
				LatteCP_itSurfaceSync(cmd);
				timerRecheck += CP_TIMER_RECHECK / 512;
			}
			break;
			case IT_SET_CONTEXT_REG:
			case IT_SET_ALL_CONTEXTS:
			{
				LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_CONTEXT>(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
			}
			break;
			case IT_SET_RESOURCE:
			{
				LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_RESOURCE>(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
			}
			break;
			case IT_SET_ALU_CONST:
			{
				LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_ALU_CONST>(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_SET_CTL_CONST:
			{
				LatteCP_itSetRegistersGeneric<mmSQ_VTX_BASE_VTX_LOC>(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_SET_SAMPLER:
			{
				LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_SAMPLER>(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_SET_CONFIG_REG:
			{
				LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_CONFIG>(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_INDIRECT_BUFFER_PRIV:
			{
				LatteCP_itIndirectBufferDepr(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_STRMOUT_BUFFER_UPDATE:
			{
				LatteCP_itStreamoutBufferUpdate(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_INDEX_TYPE:
			{
				LatteCP_itIndexType(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 1024;
				break;
			}
			case IT_NUM_INSTANCES:
			{
				LatteCP_itNumInstances(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 1024;
				break;
			}
			case IT_DRAW_INDEX_2:
			{
				DrawPassContext drawPassCtx;
				g_emucoredFirstDrawVertices = (uint32)cmd[3];
drawPassCtx.beginDrawPass();
				ecdLog_log(LogType::Force, "[TopLevel] DrawIndex2");
				LatteCP_itDrawIndex2(cmd, nWords, drawPassCtx);
				drawPassCtx.endDrawPass();
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_DRAW_INDEX_AUTO:
			{
				DrawPassContext drawPassCtx;
				g_emucoredFirstDrawVertices = (uint32)cmd[0];
drawPassCtx.beginDrawPass();
				ecdLog_log(LogType::Force, "[TopLevel] DrawIndexAuto");
				LatteCP_itDrawIndexAuto(cmd, nWords, drawPassCtx);
				drawPassCtx.endDrawPass();
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_DRAW_INDEX_IMMD:
			{
				DrawPassContext drawPassCtx;
				g_emucoredFirstDrawVertices = (uint32)cmd[0];
drawPassCtx.beginDrawPass();
				ecdLog_log(LogType::Force, "[TopLevel] DrawIndexImm");
				LatteCP_itDrawImmediate(cmd, nWords, drawPassCtx);
				drawPassCtx.endDrawPass();
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_WAIT_REG_MEM:
			{
				LatteCP_itWaitRegMem(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 16;
				break;
			}
			case IT_MEM_WRITE:
			{
				LatteCP_itMemWrite(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 128;
				break;
			}
			case IT_CONTEXT_CONTROL:
			{
				LatteCP_itContextControl(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 128;
				break;
			}
			case IT_MEM_SEMAPHORE:
			{
				LatteCP_itMemSemaphore(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 128;
				break;
			}
			case IT_LOAD_CONFIG_REG:
			{
				LatteCP_itLoadReg(cmd, nWords, LATTE_REG_BASE_CONFIG);
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_LOAD_CONTEXT_REG:
			{
				LatteCP_itLoadReg(cmd, nWords, LATTE_REG_BASE_CONTEXT);
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_LOAD_ALU_CONST:
			{
				LatteCP_itLoadReg(cmd, nWords, LATTE_REG_BASE_ALU_CONST);
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_LOAD_LOOP_CONST:
			{
				LatteCP_itLoadReg(cmd, nWords, LATTE_REG_BASE_LOOP_CONST);
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_LOAD_RESOURCE:
			{
				LatteCP_itLoadReg(cmd, nWords, LATTE_REG_BASE_RESOURCE);
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_LOAD_SAMPLER:
			{
				LatteCP_itLoadReg(cmd, nWords, LATTE_REG_BASE_SAMPLER);
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_SET_LOOP_CONST:
			{
				LatteCP_itSetRegistersGeneric<LATTE_REG_BASE_LOOP_CONST>(cmd, nWords);
				g_latteLoopConstSeen = true;
				break;
			}
			case IT_SET_PREDICATION:
			{
				LatteCP_itSetPredication(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_EVENT_WRITE_EOP:
			{
				LatteCP_itEventWriteEOP(cmd, nWords);
				break;
			}
			case IT_HLE_COPY_COLORBUFFER_TO_SCANBUFFER:
			{
				LatteCP_itHLECopyColorBufferToScanBuffer(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_HLE_TRIGGER_SCANBUFFER_SWAP:
			{
				LatteCP_signalEnterWait();
				LatteCP_itHLESwapScanBuffer(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 64;
				break;
			}
			case IT_HLE_WAIT_FOR_FLIP:
			{
				LatteCP_signalEnterWait();
				LatteCP_itHLEWaitForFlip(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 1;
				break;
			}
			case IT_HLE_REQUEST_SWAP_BUFFERS:
			{
				LatteCP_itHLERequestSwapBuffers(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 32;
				break;
			}
			case IT_HLE_CLEAR_COLOR_DEPTH_STENCIL:
			{
				LatteCP_itHLEClearColorDepthStencil(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 128;
				break;
			}
			case IT_HLE_COPY_SURFACE_NEW:
			{
				LatteCP_itHLECopySurfaceNew(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 128;
				break;
			}
			case IT_HLE_SAMPLE_TIMER:
			{
				LatteCP_itHLESampleTimer(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_HLE_SPECIAL_STATE:
			{
				LatteCP_itHLESpecialState(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_HLE_BEGIN_OCCLUSION_QUERY:
			{
				LatteCP_itHLEBeginOcclusionQuery(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_HLE_END_OCCLUSION_QUERY:
			{
				LatteCP_itHLEEndOcclusionQuery(cmd, nWords);
				timerRecheck += CP_TIMER_RECHECK / 512;
				break;
			}
			case IT_HLE_BOTTOM_OF_PIPE_CB:
			{
				LatteCP_itHLEBottomOfPipeCB(cmd, nWords);
				break;
			}
			case IT_HLE_SYNC_ASYNC_OPERATIONS:
			{
				//LatteCP_skipWords<LatteCP_readU32Deprc>(nWords);
				LatteTextureReadback_UpdateFinishedTransfers(true);
				LatteQuery_UpdateFinishedQueriesForceFinishAll();
				LatteGuestWrites_Drain();
				break;
			}
			default:
				ecd_assert_debug(false);
			}
		}
		else if (itHeaderType == 2)
		{
			// filler packet, skip this
			ecd_assert_debug(itHeader == 0x80000000);
		}
		else if (itHeaderType == 0)
		{
			uint32 registerBase = (itHeader & 0xFFFF);
			uint32 registerCount = ((itHeader >> 16) & 0x3FFF) + 1;
			if (registerBase == 0x304A)
			{
				GX2::__GX2NotifyEvent(GX2::GX2CallbackEventType::TIMESTAMP_TOP);
				LatteCP_skipWords<LatteCP_readU32Deprc>(registerCount);
			}
			else if (registerBase == 0x304B)
			{
				LatteCP_skipWords<LatteCP_readU32Deprc>(registerCount);
			}
			else
			{
				ecd_assert_debug(false);
			}
		}
		else
		{
			debug_printf("invalid itHeaderType %08x\n", itHeaderType);
			ecd_assert_debug(false);
		}
		if (timerRecheck >= CP_TIMER_RECHECK)
		{
			LatteTiming_HandleTimedVsync();
			LatteAsyncCommands_checkAndExecute();
			timerRecheck = 0;
		}
	}
}

#ifdef LATTE_CP_LOGGING
void LatteCP_DebugPrintCmdBuffer(uint32be* bufferPtr, uint32 size)
{
	uint32be* bufferPtrInitial = bufferPtr;
	uint32be* bufferPtrEnd = bufferPtr + (size/4);
	while (bufferPtr < bufferPtrEnd)
	{
		std::string strPrefix = fmt::format("[PM4 Buf {:08x} Offs {:04x}]", MEMPTR<void>(bufferPtr).GetMPTR(), (bufferPtr - bufferPtrInitial) * 4);
		uint32 itHeader = *bufferPtr;
		bufferPtr++;
		uint32 itHeaderType = (itHeader >> 30) & 3;
		if (itHeaderType == 3)
		{
			uint32 itCode = (itHeader >> 8) & 0xFF;
			uint32 nWords = ((itHeader >> 16) & 0x3FFF) + 1;
			uint32be* cmdData = bufferPtr;
			bufferPtr += nWords;
			switch (itCode)
			{
			case IT_SURFACE_SYNC:
			{
				ecdLog_log(LogType::Force, "{} IT_SURFACE_SYNC", strPrefix);
				break;
			}
			case IT_SET_CONTEXT_REG:
			{
				std::string regVals;
				for (uint32 i = 0; i < std::min<uint32>(nWords - 1, 8); i++)
					regVals.append(fmt::format("{:08x} ", cmdData[1 + i].value()));
				ecdLog_log(LogType::Force, "{} IT_SET_CONTEXT_REG Reg {:04x} RegValues {}", strPrefix, cmdData[0].value(), regVals);
			}
			case IT_SET_RESOURCE:
			{
				std::string regVals;
				for (uint32 i = 0; i < std::min<uint32>(nWords - 1, 8); i++)
					regVals.append(fmt::format("{:08x} ", cmdData[1+i].value()));
				ecdLog_log(LogType::Force, "{} IT_SET_RESOURCE Reg {:04x} RegValues {}", strPrefix, cmdData[0].value(), regVals);
				break;
			}
			case IT_SET_ALU_CONST:
			{
				ecdLog_log(LogType::Force, "{} IT_SET_ALU_CONST", strPrefix);
				break;
			}
			case IT_SET_CTL_CONST:
			{
				ecdLog_log(LogType::Force, "{} IT_SET_CTL_CONST", strPrefix);
				break;
			}
			case IT_SET_SAMPLER:
			{
				ecdLog_log(LogType::Force, "{} IT_SET_SAMPLER", strPrefix);
				break;
			}
			case IT_SET_CONFIG_REG:
			{
				ecdLog_log(LogType::Force, "{} IT_SET_CONFIG_REG", strPrefix);
				break;
			}
			case IT_INDIRECT_BUFFER_PRIV:
			{
				if (nWords != 3)
				{
					ecdLog_log(LogType::Force, "{} IT_INDIRECT_BUFFER_PRIV (malformed!)", strPrefix);
				}
				else
				{
					uint32 physicalAddress = cmdData[0];
					uint32 physicalAddressHigh = cmdData[1];
					uint32 sizeInDWords = cmdData[2];
					ecdLog_log(LogType::Force, "{} IT_INDIRECT_BUFFER_PRIV Addr {:08x} Size {:08x}", strPrefix, physicalAddress, sizeInDWords*4);
					LatteCP_DebugPrintCmdBuffer(MEMPTR<uint32be>(physicalAddress), sizeInDWords * 4);
				}
				break;
			}
			case IT_STRMOUT_BUFFER_UPDATE:
			{
				ecdLog_log(LogType::Force, "{} IT_STRMOUT_BUFFER_UPDATE", strPrefix);
				break;
			}
			case IT_INDEX_TYPE:
			{
				ecdLog_log(LogType::Force, "{} IT_INDEX_TYPE", strPrefix);
				break;
			}
			case IT_NUM_INSTANCES:
			{
				ecdLog_log(LogType::Force, "{} IT_NUM_INSTANCES", strPrefix);
				break;
			}
			case IT_DRAW_INDEX_2:
			{
				if (nWords != 5)
				{
					ecdLog_log(LogType::Force, "{} IT_DRAW_INDEX_2 (malformed!)", strPrefix);
				}
				else
				{
					uint32 ukn1 = cmdData[0];
					MPTR physIndices = cmdData[1];
					uint32 ukn2 = cmdData[2];
					uint32 count = cmdData[3];
					uint32 ukn3 = cmdData[4];
					ecdLog_log(LogType::Force, "{} IT_DRAW_INDEX_2 | Count {}", strPrefix, count);
				}
				break;
			}
			case IT_DRAW_INDEX_AUTO:
			{
				ecdLog_log(LogType::Force, "{} IT_DRAW_INDEX_AUTO", strPrefix);
				break;
			}
			case IT_DRAW_INDEX_IMMD:
			{
				ecdLog_log(LogType::Force, "{} IT_DRAW_INDEX_IMMD", strPrefix);
				break;
			}
			case IT_WAIT_REG_MEM:
			{
				ecdLog_log(LogType::Force, "{} IT_WAIT_REG_MEM", strPrefix);
				break;
			}
			case IT_MEM_WRITE:
			{
				ecdLog_log(LogType::Force, "{} IT_MEM_WRITE", strPrefix);
				break;
			}
			case IT_CONTEXT_CONTROL:
			{
				ecdLog_log(LogType::Force, "{} IT_CONTEXT_CONTROL", strPrefix);
				break;
			}
			case IT_MEM_SEMAPHORE:
			{
				ecdLog_log(LogType::Force, "{} IT_MEM_SEMAPHORE", strPrefix);
				break;
			}
			case IT_LOAD_CONFIG_REG:
			{
				ecdLog_log(LogType::Force, "{} IT_LOAD_CONFIG_REG", strPrefix);
				break;
			}
			case IT_LOAD_CONTEXT_REG:
			{
				ecdLog_log(LogType::Force, "{} IT_LOAD_CONTEXT_REG", strPrefix);
				break;
			}
			case IT_LOAD_ALU_CONST:
			{
				ecdLog_log(LogType::Force, "{} IT_LOAD_ALU_CONST", strPrefix);
				break;
			}
			case IT_LOAD_LOOP_CONST:
			{
				ecdLog_log(LogType::Force, "{} IT_LOAD_LOOP_CONST", strPrefix);
				break;
			}
			case IT_LOAD_RESOURCE:
			{
				ecdLog_log(LogType::Force, "{} IT_LOAD_RESOURCE", strPrefix);
				break;
			}
			case IT_LOAD_SAMPLER:
			{
				ecdLog_log(LogType::Force, "{} IT_LOAD_SAMPLER", strPrefix);
				break;
			}
			case IT_SET_LOOP_CONST:
			{
				ecdLog_log(LogType::Force, "{} IT_SET_LOOP_CONST", strPrefix);
				break;
			}
			case IT_SET_PREDICATION:
			{
				ecdLog_log(LogType::Force, "{} IT_SET_PREDICATION", strPrefix);
				break;
			}
			case IT_HLE_COPY_COLORBUFFER_TO_SCANBUFFER:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_COPY_COLORBUFFER_TO_SCANBUFFER", strPrefix);
				break;
			}
			case IT_HLE_TRIGGER_SCANBUFFER_SWAP:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_TRIGGER_SCANBUFFER_SWAP", strPrefix);
				break;
			}
			case IT_HLE_WAIT_FOR_FLIP:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_WAIT_FOR_FLIP", strPrefix);
				break;
			}
			case IT_HLE_REQUEST_SWAP_BUFFERS:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_REQUEST_SWAP_BUFFERS", strPrefix);
				break;
			}
			case IT_HLE_CLEAR_COLOR_DEPTH_STENCIL:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_CLEAR_COLOR_DEPTH_STENCIL", strPrefix);
				break;
			}
			case IT_HLE_COPY_SURFACE_NEW:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_COPY_SURFACE_NEW", strPrefix);
				break;
			}
			case IT_HLE_SAMPLE_TIMER:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_SAMPLE_TIMER", strPrefix);
				break;
			}
			case IT_HLE_SPECIAL_STATE:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_SPECIAL_STATE", strPrefix);
				break;
			}
			case IT_HLE_BEGIN_OCCLUSION_QUERY:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_BEGIN_OCCLUSION_QUERY", strPrefix);
				break;
			}
			case IT_HLE_END_OCCLUSION_QUERY:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_END_OCCLUSION_QUERY", strPrefix);
				break;
			}
			case IT_HLE_BOTTOM_OF_PIPE_CB:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_BOTTOM_OF_PIPE_CB", strPrefix);
				break;
			}
			case IT_HLE_SYNC_ASYNC_OPERATIONS:
			{
				ecdLog_log(LogType::Force, "{} IT_HLE_SYNC_ASYNC_OPERATIONS", strPrefix);
				break;
			}
			default:
				ecdLog_log(LogType::Force, "{} Unsupported operation code", strPrefix);
				return;
			}
		}
		else if (itHeaderType == 2)
		{
			// filler packet
		}
		else if (itHeaderType == 0)
		{
			uint32 registerBase = (itHeader & 0xFFFF);
			uint32 registerCount = ((itHeader >> 16) & 0x3FFF) + 1;
			LatteCP_skipWords<LatteCP_readU32Deprc>(registerCount);
			ecdLog_log(LogType::Force, "[LatteCP] itType=0 registerBase={:04x}", registerBase);
		}
		else
		{
			ecdLog_log(LogType::Force, "Invalid itHeaderType %08x\n", itHeaderType);
			return;
		}
	}
}
#endif
