#include <sys/auxv.h>
#include "bridge/ThreadData.h"
#include "bridge/GuestThreads.h"
#include "bridge/StateStream.h"
namespace coreinit { uint64 EmuCoreD_ShortestWaitNs(); }
#include "Cafe/OS/common/OSCommon.h"
#include "util/helpers/PerformanceHint.h"
#include "Cafe/HW/Espresso/PPCCallback.h"
#include "Cafe/HW/Espresso/PPCReservation.h"
#include "Cafe/OS/RPL/rpl.h"
#include "Cafe/OS/libs/coreinit/coreinit_Thread.h"
#include "Cafe/OS/libs/coreinit/coreinit_Time.h"
#include "Cafe/OS/libs/coreinit/coreinit_Alarm.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Cafe/OS/libs/coreinit/coreinit_GHS.h"
#include "Cafe/OS/libs/snd_core/ax.h"
#include "Cafe/OS/libs/gx2/GX2_Event.h"
#include "Cafe/HW/Espresso/Debugger/GDBStub.h"
#include "Cafe/HW/Espresso/Interpreter/PPCInterpreterInternal.h"
#include "Cafe/HW/Espresso/Recompiler/PPCRecompiler.h"

#include "util/helpers/Semaphore.h"
#include "config/EcdConfig.h"
#include "util/helpers/ConcurrentQueue.h"
#include "util/Fiber/Fiber.h"

#include "util/helpers/helpers.h"

#if defined(__clang__)
#include <arm_acle.h>
#endif

static void ConfigureHostFloatingPointEnvironment()
{
	// enable flush-to-zero and preserve NaN signs and payloads (FZ=1, DN=0)
#if defined(__clang__)
	__arm_wsr64("fpcr", (__arm_rsr64("fpcr") | (1 << 24)) & ~(1 << 25));
#elif defined(__GNUC__)
	__builtin_aarch64_set_fpcr((__builtin_aarch64_get_fpcr() | (1 << 24)) & ~(1 << 25));
#endif
}

SlimRWLock srwlock_activeThreadList;

// public list of active threads
MPTR activeThread[256];
sint32 activeThreadCount = 0;

void nnNfp_update();

namespace coreinit
{
#ifdef __arm64__
	void __OSFiberThreadEntry(uint32, uint32);
#else
	void __OSFiberThreadEntry(void* thread);
#endif
	void __OSAddReadyThreadToRunQueue(OSThread_t* thread, bool inFront);
	void __OSRemoveThreadFromRunQueues(OSThread_t* thread);
};

namespace coreinit
{
	// scheduler state
	std::atomic<bool> sSchedulerActive;
	std::vector<std::thread> sSchedulerThreads;
	std::mutex sSchedulerStateMtx;

	CafeStaticVar<OSThreadQueue> g_activeThreadQueue{coreinit::g_coreinitStaticData}; // list of all threads (can include non-detached inactive threads)

	CafeStaticVar<OSThreadQueue, 3> g_coreRunQueue{coreinit::g_coreinitStaticData};
	CounterSemaphore g_coreRunQueueThreadCount[3];
	struct alignas(256) EmuCoreDNews { std::atomic<uint32> count = 0; };
	static EmuCoreDNews s_emucoredNews[Espresso::CORE_COUNT]; // changes when the core gets a thread, the main core also for an earlier alarm

	bool g_isMulticoreMode;

	// a PPC thread's fiber can resume on another host thread: read these only through the TLS_WORKAROUND_NOINLINE
	// accessors, so the thread pointer is never one read before a Fiber::Switch (see s_schedulerLockCount)
#define t_assignedCoreIndexTLS EmuCoreD_Thread().coreIndex
#define t_schedulerFiberTLS EmuCoreD_Thread().schedulerFiber
	TLS_WORKAROUND_NOINLINE static uint32 __OSAssignedCoreIndex() { return t_assignedCoreIndexTLS; }
	TLS_WORKAROUND_NOINLINE static void __OSSetAssignedCoreIndex(uint32 coreIndex) { t_assignedCoreIndexTLS = coreIndex; }
	TLS_WORKAROUND_NOINLINE static Fiber* __OSSchedulerFiber() { return t_schedulerFiberTLS; }
	TLS_WORKAROUND_NOINLINE static void __OSSetSchedulerFiber(Fiber* fiber) { t_schedulerFiberTLS = fiber; }

	struct OSHostThread
	{
		OSHostThread(OSThread_t* thread) : m_thread(thread), m_fiber((void(*)(void*))__OSFiberThreadEntry, this, this)
		{
			ppcInstance.callbackDepth = 0;
			ppcInstance.systemStack = 0;
		}

		~OSHostThread() = default;

		OSThread_t* m_thread;
		Fiber m_fiber;
		// padding (used as stack memory in recompiler)
		uint8  padding[1024 * 128];
		PPCInterpreter_t ppcInstance;
		uint32 selectedCore;
		// for quick saves
		uint64 turnStartNs = 0; // when a turn began that has already outlasted a time slice, see __OSKeepsItsTurn
		uint64 circleSinceNs = 0; // since when the registers below are the same at the end of every slice, see __OSGoesInCircles
		uint32 circleRegisters[32]{};
		uint32 circleLR = 0, circleCTR = 0;
		bool contextIsAll = true; // between two time slices: its OSContext in the game's memory says everything about it
		sint32 condLockCount = 0; // inside OSWaitCond or OSFastCond_Wait: how often it had locked the mutex
	};

	// Quick saves, see bridge/GuestThreads.h
	static std::atomic<bool> s_holdThreads{false}; // changes with the scheduler locked
	static bool __OSMayRunWhileHeld(OSThread_t* thread);

	// set while the title is paused from the emulator menu: the main core's idle loop sleeps instead of spinning
	static std::atomic<bool> s_activeThreadsSuspended{false};

	void SuspendActiveThreads()
	{
		if (activeThreadCount == 0)
		{
			return;
		}

		s_activeThreadsSuspended.store(true, std::memory_order_relaxed);
		__OSLockScheduler();

		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			auto thread = reinterpret_cast<OSThread_t*>(memory_getPointerFromVirtualOffset(activeThread[i]));
			__OSSuspendThreadNolock(thread);
		}

		__OSUnlockScheduler();
	}

	void ResumeActiveThreads()
	{
		s_activeThreadsSuspended.store(false, std::memory_order_relaxed);
		if (activeThreadCount == 0)
		{
			return;
		}

		__OSLockScheduler();

		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			auto thread = reinterpret_cast<OSThread_t*>(memory_getPointerFromVirtualOffset(activeThread[i]));
			__OSResumeThreadInternal(thread, 1);
		}

		__OSUnlockScheduler();
	}

	std::unordered_map<OSThread_t*, OSHostThread*> s_threadToFiber;

	bool __EcdIsMulticoreMode()
	{
		return g_isMulticoreMode;
	}

	// create host thread (fiber) that will be used to run the PPC instance
	// note that host threads are fibers and not actual threads
	void __OSCreateHostThread(OSThread_t* thread)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		ecd_assert_debug(s_threadToFiber.find(thread) == s_threadToFiber.end());

		OSHostThread* hostThread = new OSHostThread(thread);
		s_threadToFiber.emplace(thread, hostThread);
	}

	// delete host thread
	void __OSDeleteHostThread(OSThread_t* thread)
	{
		static OSHostThread* _deleteQueue = nullptr;
		ecd_assert_debug(__OSHasSchedulerLock());

		if (_deleteQueue)
		{
			delete _deleteQueue;
			_deleteQueue = nullptr;
		}

		// delete with a delay (using queue of length 1)
		// since the fiber might still be in use right now we have to delay the deletion

		auto hostThread = s_threadToFiber[thread];
		s_threadToFiber.erase(thread);
		_deleteQueue = hostThread;
	}


	// add thread to active queue
	void __OSActivateThread(OSThread_t* thread)
	{
		ecd_assert_debug(__OSHasSchedulerLock());

		g_activeThreadQueue->addThread(thread, &thread->activeThreadChain); // todo - check if thread already in queue

		MPTR threadMPTR = memory_getVirtualOffsetFromPointer(thread);

		srwlock_activeThreadList.LockWrite();
		bool alreadyActive = false;
		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			if (activeThread[i] == threadMPTR)
			{
				ecd_assert_debug(false); // should not happen
				alreadyActive = true;
			}
		}
		if (alreadyActive == false)
		{
			activeThread[activeThreadCount] = threadMPTR;
			activeThreadCount++;
		}

		__OSCreateHostThread(thread);

		srwlock_activeThreadList.UnlockWrite();
	}

	// remove thread from active queue. Reset id and state
	void __OSDeactivateThread(OSThread_t* thread)
	{
		ecd_assert_debug(__OSHasSchedulerLock());

		// remove thread from active thread list
		MPTR t = memory_getVirtualOffsetFromPointer(thread);
		srwlock_activeThreadList.LockWrite();
		bool noHit = true;
		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			if (activeThread[i] == t)
			{
				activeThread[i] = activeThread[activeThreadCount - 1];
				activeThreadCount--;
				noHit = false;
				break;
			}
		}
		ecd_assert_debug(noHit == false);
		srwlock_activeThreadList.UnlockWrite();
		
		g_activeThreadQueue->removeThread(thread, &thread->activeThreadChain); // todo - check if thread in queue
		
		ecd_assert_debug(thread->state == OSThread_t::THREAD_STATE::STATE_NONE);
		thread->id = 0x8000;

		__OSTLSFreeForThread(thread);
		__OSDeleteHostThread(thread);
	}

	bool __OSIsThreadActive(OSThread_t* thread)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		MPTR threadMPTR = memory_getVirtualOffsetFromPointer(thread);
		srwlock_activeThreadList.LockWrite();
		bool isRunable = false;
		for (sint32 i = 0; i < activeThreadCount; i++)
		{
			if (activeThread[i] == threadMPTR)
			{
				srwlock_activeThreadList.UnlockWrite();
				return true;
			}
		}
		srwlock_activeThreadList.UnlockWrite();
		return false;
	}

	// thread
	OSThread_t* __currentCoreThread[3] = {};

	void OSSetCurrentThread(uint32 coreIndex, OSThread_t* thread)
	{
		if (coreIndex < 3)
			__currentCoreThread[coreIndex] = thread;
	}

	OSThread_t* OSGetCurrentThread()
	{
		PPCInterpreter_t* currentInstance = PPCInterpreter_getCurrentInstance();
		if (currentInstance == nullptr)
			return nullptr;
		return __currentCoreThread[currentInstance->spr.UPIR];
	}

	void threadEntry(PPCInterpreter_t* hCPU)
	{
		OSThread_t* currentThread = coreinit::OSGetCurrentThread();
		uint32 r3 = hCPU->gpr[3];
		uint32 r4 = hCPU->gpr[4];
		uint32 lr = hCPU->spr.LR;

		// cpp exception init callback
		//const uint32 im = OSDisableInterrupts(); -> on an actual Wii U interrupts are disabled for this callback, but there are games that yield the thread in the callback (see Angry Birds Star Wars)
		if (gCoreinitData->__cpp_exception_init_ptr != MPTR_NULL)
		{
			PPCCoreCallback(_swapEndianU32(gCoreinitData->__cpp_exception_init_ptr), &currentThread->crt.eh_globals);
		}
		//OSRestoreInterrupts(im);
		// forward to thread entrypoint
		hCPU->spr.LR = lr;
		hCPU->gpr[3] = r3;
		hCPU->gpr[4] = r4;
		hCPU->instructionPointer = currentThread->entrypoint.GetMPTR();
	}

	void coreinitExport_OSExitThreadDepr(PPCInterpreter_t* hCPU);

	void __OSInitContext(OSContext_t* ctx, MEMPTR<void> initialIP, MEMPTR<void> initialStackPointer)
	{
		ctx->SetContextMagic();
		ctx->gpr[0] = 0; // r0 is left uninitialized on console?
		for(auto& it : ctx->gpr)
			it = 0;
		ctx->gpr[1] = _swapEndianU32(initialStackPointer.GetMPTR());
		ctx->gpr[2] = _swapEndianU32(RPLLoader_GetSDA2Base());
		ctx->gpr[13] = _swapEndianU32(RPLLoader_GetSDA1Base());
		ctx->srr0 = initialIP.GetMPTR();
		ctx->cr = 0;
		ctx->ukn0A8 = 0;
		ctx->ukn0AC = 0;
		ctx->gqr[0] = 0;
		ctx->gqr[1] = 0;
		ctx->gqr[2] = 0;
		ctx->gqr[3] = 0;
		ctx->gqr[4] = 0;
		ctx->gqr[5] = 0;
		ctx->gqr[6] = 0;
		ctx->gqr[7] = 0;
		ctx->dsi_dar = 0;
		ctx->srr1 = 0x9032;
		ctx->xer = 0;
		ctx->dsi_dsisr = 0;
		ctx->upir = 0;
		ctx->boostCount = 0;
		ctx->state = 0;
		for(auto& it : ctx->coretime)
			it = 0;
		ctx->starttime = 0;
		ctx->ghs_errno = 0;
		ctx->upmc1 = 0;
		ctx->upmc2 = 0;
		ctx->upmc3 = 0;
		ctx->upmc4 = 0;
		ctx->ummcr0 = 0;
		ctx->ummcr1 = 0;
	}

	void __OSThreadInit(OSThread_t* thread, MEMPTR<void> entrypoint, uint32 argInt, MEMPTR<void> argPtr, MEMPTR<void> stackTop, uint32 stackSize, sint32 priority, uint32 upirCoreIndex, OSThread_t::THREAD_TYPE threadType)
	{
		thread->effectivePriority = priority;
		thread->type = threadType;
		thread->basePriority = priority;
		thread->SetThreadMagic();
		thread->id = 0x8000;
		thread->waitAlarm = nullptr;
		thread->entrypoint = entrypoint;
		thread->quantumTicks = 0;
		if(entrypoint)
		{
			thread->state = OSThread_t::THREAD_STATE::STATE_READY;
			thread->suspendCounter = 1;
		}
		else
		{
			thread->state = OSThread_t::THREAD_STATE::STATE_NONE;
			thread->suspendCounter = 0;
		}
		thread->exitValue = (uint32)-1;
		thread->requestFlags = OSThread_t::REQUEST_FLAG_BIT::REQUEST_FLAG_NONE;
		thread->pendingSuspend = 0;
		thread->suspendResult = 0xFFFFFFFF;
		thread->coretimeSumQuantumStart = 0;
		thread->deallocatorFunc = nullptr;
		thread->cleanupCallback = nullptr;
		thread->waitingForFastMutex = nullptr;
		thread->stateFlags = 0;
		thread->waitingForMutex = nullptr;
		memset(&thread->crt, 0, sizeof(thread->crt));
		static_assert(sizeof(thread->crt) == 0x1D8);
		thread->tlsBlocks = nullptr;
		thread->numAllocatedTLSBlocks = 0;
		thread->tlsStatus = 0;
		OSInitThreadQueueEx(&thread->joinQueue, thread);
		OSInitThreadQueueEx(&thread->suspendQueue, thread);
		thread->mutexQueue.ukn08 = thread;
		thread->mutexQueue.ukn0C = 0;
		thread->mutexQueue.tail = nullptr;
		thread->mutexQueue.head = nullptr;
		thread->ownedFastMutex.next = nullptr;
		thread->ownedFastMutex.prev = nullptr;
		thread->contendedFastMutex.next = nullptr;
		thread->contendedFastMutex.prev = nullptr;

		MEMPTR<void> alignedStackTop{MEMPTR<void>(stackTop).GetMPTR() & 0xFFFFFFF8};
		MEMPTR<uint32be> alignedStackTop32{alignedStackTop};
		alignedStackTop32[-1] = 0;
		alignedStackTop32[-2] = 0;

		__OSInitContext(&thread->context, MEMPTR<void>(RPLLoader_MakePPCCallable<threadEntry>()), (void*)(alignedStackTop32.GetPtr() - 2));
		thread->stackBase = stackTop; // without alignment
		thread->stackEnd = ((uint8*)stackTop.GetPtr() - stackSize);
		thread->context.upir = upirCoreIndex;
		thread->context.lr = _swapEndianU32(RPLLoader_MakePPCCallable<coreinitExport_OSExitThreadDepr>());
		thread->context.gpr[3] = _swapEndianU32(argInt);
		thread->context.gpr[4] = _swapEndianU32(argPtr.GetMPTR());

		*(uint32be*)((uint8*)stackTop.GetPtr() - stackSize) = 0xDEADBABE;
		thread->alarmRelatedUkn = 0;
		for(auto& it : thread->specificArray)
			it = nullptr;
		thread->context.fpscr.fpscr = 4;
		for(sint32 i=0; i<32; i++)
		{
			thread->context.fp_ps0[i] = 0.0;
			thread->context.fp_ps1[i] = 0.0;
		}
		thread->context.gqr[2] = 0x40004;
		thread->context.gqr[3] = 0x50005;
		thread->context.gqr[4] = 0x60006;
		thread->context.gqr[5] = 0x70007;

		for(sint32 i=0; i<Espresso::CORE_COUNT; i++)
			thread->context.coretime[i] = 0;

		// currentRunQueue and waitQueueLink is not initialized by COS and instead overwritten without validation
		// since we already have integrity checks in other functions, lets initialize it here
		for(sint32 i=0; i<Espresso::CORE_COUNT; i++)
			thread->currentRunQueue[i] = nullptr;
		thread->waitQueueLink.prev = nullptr;
		thread->waitQueueLink.next = nullptr;

		thread->wakeTimeRelatedUkn2 = 0;
		thread->wakeUpCount = 0;
		thread->wakeUpTime = 0;
		thread->wakeTimeRelatedUkn1 = 0x7FFFFFFFFFFFFFFF;
		thread->quantumTicks = 0;
		thread->coretimeSumQuantumStart = 0;
		thread->totalCycles = 0;

		for(auto& it : thread->padding68C)
			it = 0;
	}

	void SetThreadAffinityToCore(OSThread_t* thread, uint32 coreIndex)
	{
		ecd_assert_debug(coreIndex < 3);
		thread->attr &= ~(OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE0 | OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE1 | OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE2 | OSThread_t::ATTR_BIT::ATTR_UKN_010);
		thread->context.affinity &= 0xFFFFFFF8;
		if (coreIndex == 0)
		{
			thread->attr |= OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE0;
			thread->context.affinity |= (1<<0);
		}
		else if (coreIndex == 1)
		{
			thread->attr |= OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE1;
			thread->context.affinity |= (1<<1);
		}
		else // if (coreIndex == 2)
		{
			thread->attr |= OSThread_t::ATTR_BIT::ATTR_AFFINITY_CORE2;
			thread->context.affinity |= (1<<2);
		}
	}

	void __OSCreateThreadOnActiveThreadWorkaround(OSThread_t* thread)
	{
		__OSLockScheduler();
		bool isThreadStillActive = __OSIsThreadActive(thread);
		if (isThreadStillActive)
		{
			// workaround for games that restart threads before they correctly entered stopped/moribund state
			// seen in Fast Racing Neo at boot (0x020617BC OSCreateThread)
			ecdLog_log(LogType::Force, "Game attempting to re-initialize existing thread");
			while ((thread->state == OSThread_t::THREAD_STATE::STATE_READY || thread->state == OSThread_t::THREAD_STATE::STATE_RUNNING) && thread->suspendCounter == 0)
			{
				// wait for thread to finish
				__OSUnlockScheduler();
				OSSleepTicks(ESPRESSO_TIMER_CLOCK / 2000); // sleep 0.5ms
				__OSLockScheduler();
			}
			if (__OSIsThreadActive(thread) && thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
			{
				ecdLog_log(LogType::Force, "Calling OSCreateThread() on thread which is still active (Thread exited without detached flag). Forcing OSDetachThread()...");
				__OSUnlockScheduler();
				OSDetachThread(thread);
				__OSLockScheduler();
			}

		}
		ecd_assert_debug(__OSIsThreadActive(thread) == false);
		__OSUnlockScheduler();
	}

	bool __OSCreateThreadInternal2(OSThread_t* thread, MEMPTR<void> entrypoint, uint32 argInt, MEMPTR<void> argPtr, MEMPTR<void> stackBase, uint32 stackSize, sint32 priority, uint32 attrBits, OSThread_t::THREAD_TYPE threadType)
	{
		__OSCreateThreadOnActiveThreadWorkaround(thread);
		OSThread_t* currentThread = OSGetCurrentThread();
		if (priority < 0 || priority >= 32)
		{
			ecdLog_log(LogType::APIErrors, "OSCreateThreadInternal: Thread priority must be in range 0-31");
			return false;
		}
		if (threadType == OSThread_t::THREAD_TYPE::TYPE_IO)
		{
			priority = priority + 0x20;
		}
		else if (threadType == OSThread_t::THREAD_TYPE::TYPE_APP)
		{
			priority = priority + 0x40;
		}
		if(attrBits >= 0x20 || stackBase == nullptr || stackSize == 0)
		{
			ecdLog_logDebug(LogType::APIErrors, "OSCreateThreadInternal: Invalid attributes, stack base or size");
			return false;
		}
		uint32 im = OSDisableInterrupts();
		__OSLockScheduler(thread);

		uint32 coreIndex = PPCInterpreter_getCurrentInstance() ? OSGetCoreId() : 1;
		__OSThreadInit(thread, entrypoint, argInt, argPtr, stackBase, stackSize, priority, coreIndex, threadType);
		thread->threadName = nullptr;
		thread->context.affinity = attrBits & 7;
		thread->attr = attrBits;
		if ((attrBits & 7) == 0) // if no explicit affinity is given, use the current core
			SetThreadAffinityToCore(thread, OSGetCoreId());
		if(currentThread)
		{
			for(sint32 i=0; i<Espresso::CORE_COUNT; i++)
			{
				thread->dsiCallback[i] = currentThread->dsiCallback[i];
				thread->isiCallback[i] = currentThread->isiCallback[i];
				thread->programCallback[i] = currentThread->programCallback[i];
				thread->perfMonCallback[i] = currentThread->perfMonCallback[i];
				thread->alignmentExceptionCallback[i] = currentThread->alignmentExceptionCallback[i];
			}
			thread->context.srr1 = thread->context.srr1 | (currentThread->context.srr1 & 0x900);
			thread->context.fpscr.fpscr = thread->context.fpscr.fpscr | (currentThread->context.fpscr.fpscr & 0xF8);
		}
		else
		{
			for(sint32 i=0; i<Espresso::CORE_COUNT; i++)
			{
				thread->dsiCallback[i] = 0;
				thread->isiCallback[i] = 0;
				thread->programCallback[i] = 0;
				thread->perfMonCallback[i] = 0;
				thread->alignmentExceptionCallback[i] = nullptr;
			}
		}
		if (entrypoint)
		{
			thread->id = 0x8000;
			__OSActivateThread(thread); // also handles adding the thread to g_activeThreadQueue
		}
		__OSUnlockScheduler(thread);
		OSRestoreInterrupts(im);
		// recompile entry point function
		if (entrypoint)
			PPCRecompiler_recompileIfUnvisited(entrypoint.GetMPTR());
		return true;
	}

	bool OSCreateThreadType(OSThread_t* thread, MPTR entryPoint, sint32 numParam, void* ptrParam, void* stackTop, sint32 stackSize, sint32 priority, uint32 attr, OSThread_t::THREAD_TYPE threadType)
	{
		if(threadType != OSThread_t::THREAD_TYPE::TYPE_APP && threadType != OSThread_t::THREAD_TYPE::TYPE_IO)
		{
			ecdLog_logDebug(LogType::APIErrors, "OSCreateThreadType: Invalid thread type");
			ecd_assert_suspicious();
			return false;
		}
		return __OSCreateThreadInternal2(thread, MEMPTR<void>(entryPoint), numParam, ptrParam, stackTop, stackSize, priority, attr, threadType);
	}

	bool OSCreateThread(OSThread_t* thread, MPTR entryPoint, sint32 numParam, void* ptrParam, void* stackTop, sint32 stackSize, sint32 priority, uint32 attr)
	{
		return __OSCreateThreadInternal2(thread, MEMPTR<void>(entryPoint), numParam, ptrParam, stackTop, stackSize, priority, attr, OSThread_t::THREAD_TYPE::TYPE_APP);
	}

	// similar to OSCreateThreadType, but can be used to create any type of thread
	bool __OSCreateThreadType(OSThread_t* thread, MPTR entryPoint, sint32 numParam, void* ptrParam, void* stackTop, sint32 stackSize, sint32 priority, uint32 attr, OSThread_t::THREAD_TYPE threadType)
	{
		return __OSCreateThreadInternal2(thread, MEMPTR<void>(entryPoint), numParam, ptrParam, stackTop, stackSize, priority, attr, threadType);
	}

	bool OSRunThread(OSThread_t* thread, MPTR funcAddress, sint32 numParam, void* ptrParam)
	{
		__OSLockScheduler();

		ecd_assert_debug(PPCInterpreter_getCurrentInstance() == nullptr || OSGetCurrentThread() != thread); // called on self, what should this function do?

		if (thread->state != OSThread_t::THREAD_STATE::STATE_NONE && thread->state != OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			// unsure about this case
			ecdLog_logDebug(LogType::Force, "OSRunThread called on thread which cannot be ran");
			__OSUnlockScheduler();
			return false;
		}

		if (thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			thread->state = OSThread_t::THREAD_STATE::STATE_NONE;
			coreinit::__OSDeactivateThread(thread);
			coreinit::__OSRemoveThreadFromRunQueues(thread);
		}

		// set thread state
		// todo - this should fully reinitialize the thread?

		thread->entrypoint = funcAddress;
		thread->context.srr0 = RPLLoader_MakePPCCallable<threadEntry>();
		thread->context.lr = _swapEndianU32(RPLLoader_MakePPCCallable<coreinitExport_OSExitThreadDepr>());
		thread->context.gpr[3] = _swapEndianU32(numParam);
		thread->context.gpr[4] = _swapEndianU32(memory_getVirtualOffsetFromPointer(ptrParam));
		thread->suspendCounter = 0;	// verify

		MPTR threadMPTR = memory_getVirtualOffsetFromPointer(thread);

		coreinit::__OSActivateThread(thread);
		thread->state = OSThread_t::THREAD_STATE::STATE_READY;

		__OSAddReadyThreadToRunQueue(thread);

		__OSUnlockScheduler();

		return true;
	}

	void OSExitThread(sint32 exitValue)
	{
		PPCInterpreter_t* hCPU = PPCInterpreter_getCurrentInstance();
		hCPU->gpr[3] = exitValue;
		OSThread_t* currentThread = coreinit::OSGetCurrentThread();

		// thread cleanup callback
		if (currentThread->cleanupCallback)
		{
			currentThread->stateFlags = _swapEndianU32(_swapEndianU32(currentThread->stateFlags) | 0x00000001);
			PPCCoreCallback(currentThread->cleanupCallback.GetMPTR(), currentThread, currentThread->stackEnd);
		}
		// cpp exception cleanup
		if (gCoreinitData->__cpp_exception_cleanup_ptr != 0 && currentThread->crt.eh_globals != nullptr)
		{
			PPCCoreCallback(_swapEndianU32(gCoreinitData->__cpp_exception_cleanup_ptr), &currentThread->crt.eh_globals);
			currentThread->crt.eh_globals = nullptr;
		}
		// set exit code
		currentThread->exitValue = exitValue;

		__OSLockScheduler();

		// release held synchronization primitives
		if (!currentThread->mutexQueue.isEmpty())
		{
			ecdLog_log(LogType::Force, "OSExitThread: Thread is holding mutexes");
			while (true)
			{
				OSMutex* mutex = currentThread->mutexQueue.getFirst();
				if (!mutex)
					break;
				if (mutex->owner != currentThread)
				{
					ecdLog_log(LogType::Force, "OSExitThread: Thread is holding mutex which it doesn't own");
					currentThread->mutexQueue.removeMutex(mutex);
					continue;
				}
				coreinit::OSUnlockMutexInternal(mutex);
			}
		}
		// todo - release all fast mutexes

		// handle join queue
		if (!currentThread->joinQueue.isEmpty())
			currentThread->joinQueue.wakeupEntireWaitQueue(false);
	
		if ((currentThread->attr & 8) != 0)
		{
			// deactivate thread since it is detached
			currentThread->state = OSThread_t::THREAD_STATE::STATE_NONE;
			coreinit::__OSDeactivateThread(currentThread);
			// queue call to thread deallocator if set
			if (!currentThread->deallocatorFunc.IsNull())
				__OSQueueThreadDeallocation(currentThread);
		}
		else
		{
			// non-detached threads remain active
			currentThread->state = OSThread_t::THREAD_STATE::STATE_MORIBUND;
		}
		PPCCore_switchToSchedulerWithLock();
	}

	void OSSetThreadSpecific(uint32 index, void* value)
	{
		OSThread_t* currentThread = OSGetCurrentThread();
		if (index >= (uint32)currentThread->specificArray.size())
			return;
		currentThread->specificArray[index] = value;
	}

	void* OSGetThreadSpecific(uint32 index)
	{
		OSThread_t* currentThread = OSGetCurrentThread();
		if (index >= (uint32)currentThread->specificArray.size())
			return nullptr;
		return currentThread->specificArray[index].GetPtr();
	}

	void OSSetThreadName(OSThread_t* thread, const char* name)
	{
		thread->threadName = name;
	}

	const char* OSGetThreadName(OSThread_t* thread)
	{
		return thread->threadName.GetPtr();
	}

	void coreinitExport_OSExitThreadDepr(PPCInterpreter_t* hCPU)
	{
		ppcDefineParamU32(exitCode, 0);
		OSExitThread(exitCode);
	}

	void OSYieldThread()
	{
		PPCCore_switchToScheduler();
	}

	void _OSSleepTicks_alarmHandler(uint64 currentTick, void* context)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		OSThreadQueue* threadQueue = (OSThreadQueue*)context;
		threadQueue->wakeupEntireWaitQueue(false);
	}

	void OSSleepTicks(uint64 ticks)
	{
		if (ticks != 0)
			ticks = std::max<uint64>(ticks, EspressoTime::ConvertNsToTimerTicks(EmuCoreD_ShortestWaitNs()));
		ecd_assert_debug(__OSHasSchedulerLock() == false);
		StackAllocator<OSThreadQueue> _threadQueue;
		OSInitThreadQueue(_threadQueue.GetPointer());
		__OSLockScheduler();
		OSHostAlarm* hostAlarm = OSHostAlarmCreate(OSGetTime() + ticks, 0, _OSSleepTicks_alarmHandler, _threadQueue.GetPointer());
		_threadQueue.GetPointer()->queueAndWait(OSGetCurrentThread());
		OSHostAlarmDestroy(hostAlarm);
		__OSUnlockScheduler();
	}

	void OSDetachThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		thread->attr |= OSThread_t::ATTR_BIT::ATTR_DETACHED;
		if (thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			// exit thread
			// ?

			// todo -> call deallocator
			thread->state = OSThread_t::THREAD_STATE::STATE_NONE;
			thread->id = 0x8000;
			coreinit::__OSDeactivateThread(thread);
			if (!thread->joinQueue.isEmpty())
			{
				// handle join queue
				thread->joinQueue.wakeupEntireWaitQueue(true);
			}
		}
		__OSUnlockScheduler();
	}

	bool OSJoinThread(OSThread_t* thread, uint32be* exitValue)
	{
		__OSLockScheduler();

		if ((thread->attr & OSThread_t::ATTR_DETACHED) == 0 && thread->state != OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			ecd_assert_debug(thread->joinQueue.isEmpty());
			// thread still running, wait in join queue
			thread->joinQueue.queueAndWait(OSGetCurrentThread());
		}
		else if (thread->state != OSThread_t::THREAD_STATE::STATE_MORIBUND)
		{
			// cannot join detached and active threads
			ecdLog_logDebug(LogType::Force, "Cannot join detached active thread");
			__OSUnlockScheduler();
			return false;
		}

		// thread already ended and is still attached, get return value
		ecd_assert_debug(thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND);
		ecd_assert_debug((thread->attr & OSThread_t::ATTR_DETACHED) == 0);
		if (exitValue)
			*exitValue = thread->exitValue;
		// end thread
		thread->state = OSThread_t::THREAD_STATE::STATE_NONE;
		__OSDeactivateThread(thread);
		coreinit::__OSRemoveThreadFromRunQueues(thread);
		thread->id = 0x8000;

		if (!thread->deallocatorFunc.IsNull())
		{
			__OSQueueThreadDeallocation(thread);
			PPCCore_switchToSchedulerWithLock(); // make sure the deallocation function runs before we return
		}

		__OSUnlockScheduler();

		return true;
	}

	// adds the thread to each core's run queue if in runable state
	// inFront: before the threads of the same priority, for one that never gave its turn away
	void __OSAddReadyThreadToRunQueue(OSThread_t* thread, bool inFront)
	{
        ecd_assert_debug(MMU_IsInPPCMemorySpace(thread));
        ecd_assert_debug(thread->IsValidMagic());
		ecd_assert_debug(__OSHasSchedulerLock());

		if (thread->state != OSThread_t::THREAD_STATE::STATE_READY)
			return;
		if (thread->suspendCounter != 0)
			return;
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
		{
			if (thread->currentRunQueue[i] != nullptr)
				continue; // already on the queue
			// check affinity
			if(!thread->context.hasCoreAffinitySet(i))
				continue;
			if (inFront)
				g_coreRunQueue.GetPtr()[i].addThreadInFront(thread, thread->linkRun + i);
			else
				g_coreRunQueue.GetPtr()[i].addThread(thread, thread->linkRun + i);
			thread->currentRunQueue[i] = (g_coreRunQueue.GetPtr() + i);
			g_coreRunQueueThreadCount[i].increment();
			s_emucoredNews[i].count.fetch_add(1);
		}
	}

	void __OSRemoveThreadFromRunQueues(OSThread_t* thread)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
		{
			if(thread->currentRunQueue[i] == nullptr)
				continue;
			g_coreRunQueue.GetPtr()[i].removeThread(thread, thread->linkRun + i);
			thread->currentRunQueue[i] = nullptr;
			g_coreRunQueueThreadCount[i].decrement();
		}
	}

	// returns true if thread runs on same core and has higher priority
	bool __OSCoreShouldSwitchToThread(OSThread_t* currentThread, OSThread_t* newThread, bool sharedPriorityAndAffinityWorkaround)
	{
		uint32 coreIndex = OSGetCoreId();
		if (!newThread->context.hasCoreAffinitySet(coreIndex))
			return false;
		// special case: if current and new thread are running only on the same core then reschedule even if priority is equal
		// this resolves a deadlock in Just Dance 2019 where one thread would always reacquire the same mutex within it's timeslice, blocking another thread on the same core from acquiring it
		if (sharedPriorityAndAffinityWorkaround && (1<<coreIndex) == newThread->context.affinity && currentThread->context.affinity == newThread->context.affinity && currentThread->effectivePriority == newThread->effectivePriority)
			return true;
		// otherwise reschedule if new thread has higher priority
		return newThread->effectivePriority < currentThread->effectivePriority;
	}

	sint32 __OSResumeThreadInternal(OSThread_t* thread, sint32 resumeCount)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		sint32 previousSuspendCount = thread->suspendCounter;
		ecd_assert_debug(previousSuspendCount >= 0);
		if (previousSuspendCount == 0)
		{
			ecdLog_log(LogType::APIErrors, "OSResumeThread: Resuming thread 0x{:08x} which isn't suspended", MEMPTR<OSThread_t>(thread).GetMPTR());
			return 0;
		}
		thread->suspendCounter = previousSuspendCount - resumeCount;
		if (thread->suspendCounter < 0)
			thread->suspendCounter = 0;
		if (thread->suspendCounter == 0)
		{
			__OSAddReadyThreadToRunQueue(thread);
			// set awakened time if thread is ready
			// todo - only set this once?
			thread->wakeUpTime = PPCInterpreter_getMainCoreCycleCounter();
			// reschedule if thread has higher priority
			if (PPCInterpreter_getCurrentInstance() && __OSCoreShouldSwitchToThread(coreinit::OSGetCurrentThread(), thread, false))
				PPCCore_switchToSchedulerWithLock();
		}
		return previousSuspendCount;
	}

	sint32 OSResumeThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		sint32 previousSuspendCount = __OSResumeThreadInternal(thread, 1);
		__OSUnlockScheduler();
		return previousSuspendCount;
	}

	void OSContinueThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		__OSResumeThreadInternal(thread, thread->suspendCounter);
		__OSUnlockScheduler();
	}

	void __OSSuspendThreadInternal(OSThread_t* thread)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		ecd_assert_debug(thread->state != OSThread_t::THREAD_STATE::STATE_NONE && thread->state != OSThread_t::THREAD_STATE::STATE_MORIBUND); // how to handle these?

		sint32 previousSuspendCount = thread->suspendCounter;

		if (OSGetCurrentThread() == thread)
		{
			thread->suspendCounter = thread->suspendCounter + 1;
			PPCCore_switchToSchedulerWithLock();
		}
		else
		{
			thread->suspendCounter = thread->suspendCounter + 1;
			if (previousSuspendCount == 0)
			{
				__OSRemoveThreadFromRunQueues(thread);
				// todo - if thread is still running find a way to cancel it's timeslice immediately
			}
		}
	}

	void OSSuspendThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		__OSSuspendThreadInternal(thread);
		__OSUnlockScheduler();
	}

    void __OSSuspendThreadNolock(OSThread_t* thread)
    {
        __OSSuspendThreadInternal(thread);
    }

	void OSSleepThread(OSThreadQueue* threadQueue)
	{
		__OSLockScheduler();
		threadQueue->queueAndWait(OSGetCurrentThread());
		__OSUnlockScheduler();
	}

	void OSWakeupThread(OSThreadQueue* threadQueue)
	{
		__OSLockScheduler();
		threadQueue->wakeupEntireWaitQueue(true);
		__OSUnlockScheduler();
	}

	bool OSSetThreadAffinity(OSThread_t* thread, uint32 affinityMask)
	{
		ecd_assert_debug((affinityMask & ~7) == 0);
		__OSLockScheduler();
		uint32 prevAffinityMask = thread->context.getAffinity();
		if (thread->state == OSThread_t::THREAD_STATE::STATE_RUNNING)
		{
			thread->attr = (thread->attr & ~7) | (affinityMask & 7);
			thread->context.setAffinity(affinityMask);
			// should this reschedule the thread?
		}
		else if (prevAffinityMask != affinityMask)
		{
            if(thread->state != OSThread_t::THREAD_STATE::STATE_NONE)
            {
                __OSRemoveThreadFromRunQueues(thread);
                thread->attr = (thread->attr & ~7) | (affinityMask & 7);
                thread->context.setAffinity(affinityMask);
                __OSAddReadyThreadToRunQueue(thread);
            }
            else
            {
                thread->attr = (thread->attr & ~7) | (affinityMask & 7);
                thread->context.setAffinity(affinityMask);
            }
		}
		__OSUnlockScheduler();
		return true;
	}

	uint32 OSGetThreadAffinity(OSThread_t* thread)
	{
		auto affinityMask = thread->context.getAffinity();
		ecd_assert_debug((affinityMask & ~7) == 0);
		return affinityMask;
	}

	void* OSSetThreadDeallocator(OSThread_t* thread, void* newDeallocatorFunc)
	{
		__OSLockScheduler();
		void* previousFunc = thread->deallocatorFunc.GetPtr();
		thread->deallocatorFunc = newDeallocatorFunc;
		__OSUnlockScheduler();
		return previousFunc;
	}

	void* OSSetThreadCleanupCallback(OSThread_t* thread, void* cleanupCallback)
	{
		__OSLockScheduler();
		void* previousFunc = thread->cleanupCallback.GetPtr();
		thread->cleanupCallback = cleanupCallback;
		__OSUnlockScheduler();
		return previousFunc;
	}

	void __OSSetThreadBasePriority(OSThread_t* thread, sint32 newPriority)
	{
		ecd_assert_debug(newPriority >= 0 && newPriority < 32);
		newPriority += OSThread_t::GetTypePriorityBase(thread->type);
		thread->basePriority = newPriority;
	}

	// ECD: priority inheritance for OSMutex, as Cafe OS does: a thread waiting for a mutex lends its priority to the
	// owner (and down the chain when that owner waits for another mutex) until the owner unlocks it. Without it a low
	// priority owner on a core kept busy by a middle priority thread never runs again: Smash Bros. froze loading a stage
	// on the RP5 with ResourceSystem:Compaction (93) holding the mutex the loader (65) wanted while MultitaskEngine (80)
	// kept core 0. tuning.txt mutex_inherit=0 turns it off.
	static bool __OSMutexPriorityInheritance()
	{
		static const bool s_on = PerfLog::Tunable("mutex_inherit", 1) != 0;
		return s_on;
	}

	void __OSUpdateThreadEffectivePriority(OSThread_t* thread)
	{
		if (thread->context.boostCount != 0)
		{
			// temporarily boosted threads have their priority set to 0 (maximum)
			thread->effectivePriority = 0;
			return;
		}
		sint32 priority = thread->basePriority;
		if (__OSMutexPriorityInheritance())
		{
			// the most urgent thread waiting for a mutex this thread holds
			uint32 guard = 0;
			for (OSMutex* mutex = thread->mutexQueue.head.GetPtr(); mutex && guard < 4096; mutex = mutex->next.GetPtr(), guard++)
				for (OSThread_t* waiter = mutex->threadQueue.head.GetPtr(); waiter && guard < 4096; waiter = waiter->waitQueueLink.next.GetPtr(), guard++)
					priority = std::min<sint32>(priority, waiter->effectivePriority);
		}
		thread->effectivePriority = priority;
	}

	void __OSMutexLendPriority(OSMutex* mutex, OSThread_t* waiter)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		if (!__OSMutexPriorityInheritance())
			return;
		const sint32 priority = waiter->effectivePriority;
		for (int depth = 0; mutex && depth < 16; depth++)
		{
			OSThread_t* owner = mutex->owner.GetPtr();
			if (!owner || owner == waiter || owner->effectivePriority <= priority)
				break;
			owner->effectivePriority = priority;
			mutex = owner->waitingForMutex.GetPtr();
		}
	}

	bool OSSetThreadPriority(OSThread_t* thread, sint32 newPriority)
	{
		if (newPriority < 0 || newPriority >= 0x20)
		{
			ecdLog_log(LogType::APIErrors, "OSSetThreadPriority: Thread priority must be in range 0-31");
			return false; // invalid priority value
		}
		__OSLockScheduler();
		__OSSetThreadBasePriority(thread, newPriority);
		__OSUpdateThreadEffectivePriority(thread);
		// reschedule if needed
		OSThread_t* currentThread = OSGetCurrentThread();
		if (currentThread && currentThread != thread)
		{
			if (__OSCoreShouldSwitchToThread(currentThread, thread, false))
				PPCCore_switchToSchedulerWithLock();
		}
		__OSUnlockScheduler();
		return true;
	}

	sint32 OSGetThreadPriority(OSThread_t* thread)
	{
		sint32 threadPriority = thread->basePriority;
		OSThread_t::THREAD_TYPE threadType = thread->type;
		threadPriority -= OSThread_t::GetTypePriorityBase(threadType);
		ecd_assert_debug(threadPriority >= 0 && threadPriority < 32);
		return threadPriority;
	}

	bool OSIsThreadTerminated(OSThread_t* thread)
	{
		__OSLockScheduler();
		bool isTerminated = false;
		if (thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND || thread->state == OSThread_t::THREAD_STATE::STATE_NONE)
			isTerminated = true;
		__OSUnlockScheduler();
		return isTerminated;
	}

	bool OSIsThreadSuspended(OSThread_t* thread)
	{
		__OSLockScheduler();
		sint32 suspendCounter = thread->suspendCounter;
		__OSUnlockScheduler();
		return suspendCounter > 0;
	}

    bool OSIsThreadRunningNoLock(OSThread_t* thread)
    {
        ecd_assert_debug(__OSHasSchedulerLock());
        return thread->state == OSThread_t::THREAD_STATE::STATE_RUNNING;
    }

    bool OSIsThreadRunning(OSThread_t* thread)
    {
        bool isRunning = false;
        __OSLockScheduler();
        isRunning = OSIsThreadRunningNoLock(thread);
        __OSUnlockScheduler();
        return isRunning;
    }

    void OSCancelThread(OSThread_t* thread)
	{
		__OSLockScheduler();
		ecd_assert_debug(thread->requestFlags == 0 || thread->requestFlags == OSThread_t::REQUEST_FLAG_CANCEL); // todo - how to handle cases where other flags are already set?
		thread->requestFlags = OSThread_t::REQUEST_FLAG_CANCEL;
		__OSUnlockScheduler();
		// if the canceled thread is self, then exit immediately
		if (thread == OSGetCurrentThread())
			OSExitThread(-1);
	}

	void OSTestThreadCancelInternal()
	{
		// also handles suspend request ?
		ecd_assert_debug(__OSHasSchedulerLock());
		OSThread_t* thread = OSGetCurrentThread();
		if (thread->requestFlags == OSThread_t::REQUEST_FLAG_CANCEL)
		{
			__OSUnlockScheduler();
			OSExitThread(-1);
		}
	}

	void OSTestThreadCancel()
	{
		__OSLockScheduler();
		OSTestThreadCancelInternal();
		__OSUnlockScheduler();
	}

	void __OSSwitchToThreadFiber(OSThread_t* thread, uint32 coreIndex)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		ecd_assert_debug(s_threadToFiber.find(thread) != s_threadToFiber.end());

		OSHostThread* hostThread = s_threadToFiber.find(thread)->second;
		hostThread->selectedCore = coreIndex;
		Fiber::Switch(hostThread->m_fiber);
	}

	void __OSThreadLoadContext(PPCInterpreter_t* hCPU, OSThread_t* thread)
	{
		// load GPR
		for (uint32 i = 0; i < 32; i++)
			hCPU->gpr[i] = _swapEndianU32(thread->context.gpr[i]);

		// load SPR cr, lr, ctr, xer
		ppc_setCR(hCPU, thread->context.cr);
		hCPU->spr.LR = _swapEndianU32(thread->context.lr);
		hCPU->spr.CTR = thread->context.ctr;
		PPCInterpreter_setXER(hCPU, thread->context.xer);

		hCPU->fpscr = thread->context.fpscr.fpscr;

		// store floating point and Gekko registers
		for (uint32 i = 0; i < 32; i++)
		{
			hCPU->fpr[i].fp0int = thread->context.fp_ps0[i];
			hCPU->fpr[i].fp1int = thread->context.fp_ps1[i];
		}

		for (uint32 i = 0; i < 8; i++)
		{
			hCPU->spr.UGQR[0 + i] = thread->context.gqr[i];
		}

		hCPU->instructionPointer = thread->context.srr0;
	}

	void __OSThreadStoreContext(PPCInterpreter_t* hCPU, OSThread_t* thread)
	{
		// store GPR
		for (uint32 i = 0; i < 32; i++)
			thread->context.gpr[i] = _swapEndianU32(hCPU->gpr[i]);
		// store SPRs
		thread->context.cr = ppc_getCR(hCPU);
		thread->context.lr = _swapEndianU32(hCPU->spr.LR);
		thread->context.ctr = hCPU->spr.CTR;
		thread->context.xer = PPCInterpreter_getXER(hCPU);

		thread->context.fpscr.fpscr = hCPU->fpscr;
		thread->context.fpscr.padding = 0;

		// store floating point and Gekko registers
		for (uint32 i = 0; i < 32; i++)
		{
			thread->context.fp_ps0[i] = hCPU->fpr[i].fp0int;
			thread->context.fp_ps1[i] = hCPU->fpr[i].fp1int;
		}

		for (uint32 i = 0; i < 8; i++)
		{
			thread->context.gqr[i] = hCPU->spr.UGQR[0 + i];
		}

		thread->context.srr0 = hCPU->instructionPointer;
	}

	// slice_probe=N logs every thread that kept its core for more than N ms: others, such as the sound, had to wait
	static uint64 __OSSliceProbeNs()
	{
		static const uint64 s_ns = (uint64)PerfLog::Tunable("slice_probe", 0) * 1'000'000;
		return s_ns;
	}
	static uint64 s_sliceStartNs[PPC_CORE_COUNT]{};

	std::string __OSDescribeThread(OSThread_t* thread, uint32 ip, uint32 lr)
	{
		const uint32 opcode = ip ? memory_readU32(ip) : 0;
		return fmt::format("{:08x} {} pri {} at {:08x} lr {:08x} {}", memory_getVirtualOffsetFromPointer(thread), thread->threadName ? thread->threadName.GetPtr() : "-",
			(sint32)thread->effectivePriority, ip, lr, (opcode >> 26) == 1 ? osLib_getFunctionName(opcode & 0xFFFF) : "");
	}

	static void __OSReportLongSlice(OSThread_t* thread, PPCInterpreter_t* hCPU)
	{
		const uint32 core = PPCInterpreter_getCoreIndex(hCPU);
		const uint64 start = std::exchange(s_sliceStartNs[core], 0), now = PerfHint::NowNs();
		if (start != 0 && now - start >= __OSSliceProbeNs())
			ecdLog_log(LogType::Force, "SliceProbe: core {} {} ms, cycles left {}: {}", core, (now - start) / 1'000'000, hCPU->remainingCycles,
				__OSDescribeThread(thread, hCPU->instructionPointer, hCPU->spr.LR));
	}

	// slice_probe: a thread that never stopped gives way. Who is it, and who had to wait for it?
	static void __OSReportGivenTurn(OSHostThread* hostThread)
	{
		std::string text = __OSDescribeThread(hostThread->m_thread, hostThread->ppcInstance.instructionPointer, hostThread->ppcInstance.spr.LR);
		for (auto& [thread, host] : s_threadToFiber)
		{
			const OSThread_t::THREAD_STATE state = thread->state;
			if (state == OSThread_t::THREAD_STATE::STATE_READY || state == OSThread_t::THREAD_STATE::STATE_RUNNING || state == OSThread_t::THREAD_STATE::STATE_WAITING)
				text += fmt::format("\n  state {} affinity {} {}", (uint32)state, (uint32)thread->context.affinity, __OSDescribeThread(thread, thread->context.srr0, _swapEndianU32(thread->context.lr)));
			else
				continue;
			uint32 stack = _swapEndianU32(thread->context.gpr[1]); // who called whom
			for (int i = 0; i < 12 && stack >= thread->stackEnd.GetMPTR() && stack < thread->stackBase.GetMPTR(); i++)
			{
				stack = memory_readU32(stack);
				if (stack < thread->stackEnd.GetMPTR() || stack >= thread->stackBase.GetMPTR())
					break;
				text += fmt::format(" < {:08x}", memory_readU32(stack + 4));
			}
			if (state == OSThread_t::THREAD_STATE::STATE_RUNNING)
				for (int i = 3; i < 32; i++)
					text += fmt::format(" r{}={:08x}", i, _swapEndianU32(thread->context.gpr[i]));
		}
		ecdLog_log(LogType::Force, "SliceProbe: core {} endless wait of {}", PPCInterpreter_getCoreIndex(&hostThread->ppcInstance), text);
	}

	// An endless wait shows long before the 200 ms of __OSKeepsItsTurn: the thread goes round in a few instructions and its registers are the same at the
	// end of every slice. The garbage collector of Mass Effect 3 waits like that for the main thread to empty its buffer.
	static bool __OSGoesInCircles(OSHostThread* hostThread, uint64 now)
	{
		static const uint64 s_ns = (uint64)PerfLog::Tunable("circle_us", 500) * 1000; // 0 = never
		PPCInterpreter_t& cpu = hostThread->ppcInstance;
		if (s_ns == 0 || g_coreRunQueueThreadCount[PPCInterpreter_getCoreIndex(&cpu)].isZero())
			return false;
		// r0, r11 and r12 only carry values from one instruction to the next
		const bool same = hostThread->circleLR == cpu.spr.LR && hostThread->circleCTR == cpu.spr.CTR && memcmp(hostThread->circleRegisters + 1, cpu.gpr + 1, 10 * sizeof(uint32)) == 0 &&
			memcmp(hostThread->circleRegisters + 13, cpu.gpr + 13, 19 * sizeof(uint32)) == 0;
		if (same && hostThread->circleSinceNs != 0)
			return now - hostThread->circleSinceNs >= s_ns;
		hostThread->circleLR = cpu.spr.LR;
		hostThread->circleCTR = cpu.spr.CTR; // a delay loop only counts there
		memcpy(hostThread->circleRegisters, cpu.gpr, sizeof(hostThread->circleRegisters));
		hostThread->circleSinceNs = now;
		return false;
	}

	// The console's system never takes the CPU from a thread for another one of the same priority: it runs until it waits,
	// yields or a more important thread is ready. Our time slices end all the time, to look at alarms and the like, and the
	// thread then stays the first of its priority. Going to the end of the queue instead let threads of equal priority cut
	// into each other where games don't expect it: Watch Dogs closed its intro video while another thread decoded it.
	// A thread that never stops for 200 ms does let the others run, that is an endless wait only an emulator can end up in.
	// perf/tuning.txt equal_turns=1: equal threads take turns every time slice, as before
	static bool __OSKeepsItsTurn(OSHostThread* hostThread, SwitchReason reason)
	{
		static const bool s_equalTurns = PerfLog::Tunable("equal_turns", 0) != 0;
		if (reason == SwitchReason::Overtaken && !s_equalTurns)
		{
			// by a more important thread, not by an equal one (see __OSCoreShouldSwitchToThread)
			const uint32 coreIndex = PPCInterpreter_getCoreIndex(&hostThread->ppcInstance);
			for (OSThread_t* t = g_coreRunQueue.GetPtr()[coreIndex].head.GetPtr(); t; t = t->linkRun[coreIndex].next.GetPtr())
				if (t->effectivePriority < hostThread->m_thread->effectivePriority)
					return true;
		}
		// skippedCycles: the slice was cut short to give the turn away (PPCInterpreter_relinquishTimeslice)
		if (reason != SwitchReason::SliceEnded || s_equalTurns || hostThread->ppcInstance.skippedCycles != 0)
		{
			hostThread->turnStartNs = hostThread->circleSinceNs = 0;
			return false;
		}
		const uint64 now = PerfHint::NowNs();
		if (hostThread->turnStartNs == 0)
			hostThread->turnStartNs = now;
		if (now - hostThread->turnStartNs < 200'000'000 && !__OSGoesInCircles(hostThread, now))
			return true;
		if (__OSSliceProbeNs() != 0) [[unlikely]]
			__OSReportGivenTurn(hostThread);
		hostThread->turnStartNs = hostThread->circleSinceNs = 0;
		return false;
	}

	void __OSStoreThread(OSThread_t* thread, PPCInterpreter_t* hCPU, bool keepTurn)
	{
		if (thread->state == OSThread_t::THREAD_STATE::STATE_RUNNING)
		{
			thread->state = OSThread_t::THREAD_STATE::STATE_READY;
			__OSAddReadyThreadToRunQueue(thread, keepTurn);
		}
		else if (thread->state == OSThread_t::THREAD_STATE::STATE_MORIBUND || thread->state == OSThread_t::THREAD_STATE::STATE_NONE || thread->state == OSThread_t::THREAD_STATE::STATE_WAITING)
		{
			// thread exited or suspending/waiting
		}
		else
		{
			ecd_assert_debug(false);
		}

		thread->requestFlags = (OSThread_t::REQUEST_FLAG_BIT)(thread->requestFlags & OSThread_t::REQUEST_FLAG_CANCEL); // remove all flags except cancel flag

		// update total cycles
		sint64 executedCycles = (sint64)thread->quantumTicks - (sint64)hCPU->remainingCycles;
		executedCycles = std::max<sint64>(executedCycles, 0);
		if (executedCycles < (sint64)hCPU->skippedCycles)
			executedCycles = 0;
		else
			executedCycles -= hCPU->skippedCycles;
		thread->totalCycles += (uint64)executedCycles;
		if (__OSSliceProbeNs() != 0) [[unlikely]]
			__OSReportLongSlice(thread, hCPU);
		// store context and set current thread to null
		__OSThreadStoreContext(hCPU, thread);
		OSSetCurrentThread(OSGetCoreId(), nullptr);
		PPCInterpreter_setCurrentInstance(nullptr);
	}

	void __OSLoadThread(OSThread_t* thread, PPCInterpreter_t* hCPU, uint32 coreIndex)
	{
		hCPU->LSQE = 1;
		hCPU->PSE = 1;
		hCPU->reservedMemAddr = MPTR_NULL;
		hCPU->reservedMemValue = 0;
		hCPU->reservationEntries = PPCReservation::s_entries;
		hCPU->spr.UPIR = coreIndex;
		hCPU->coreInterruptMask = 1;
		PPCInterpreter_setCurrentInstance(hCPU);
		OSSetCurrentThread(OSGetCoreId(), thread);
		__OSThreadLoadContext(hCPU, thread);
		thread->context.upir = coreIndex;
		thread->quantumTicks = ppcThreadQuantum;
		// statistics
		thread->wakeUpTime = PPCInterpreter_getMainCoreCycleCounter();
		thread->wakeUpCount = thread->wakeUpCount + 1;
	}

	uint32 s_lehmer_lcg[PPC_CORE_COUNT] = { 0 };

	void __OSThreadStartTimeslice(OSThread_t* thread, PPCInterpreter_t* hCPU)
	{
		uint32 coreIndex = PPCInterpreter_getCoreIndex(hCPU);
		if (__OSSliceProbeNs() != 0) [[unlikely]]
			s_sliceStartNs[coreIndex] = PerfHint::NowNs();
		// run one timeslice
		hCPU->remainingCycles = ppcThreadQuantum;
		hCPU->skippedCycles = 0;
		if (s_holdThreads.load(std::memory_order_relaxed) && hCPU->callbackDepth == 0) [[unlikely]]
		{
			hCPU->remainingCycles = 1; // only to the end of the system function it is in
			return;
		}
		// we add a slight randomized variance to the thread quantum to avoid getting stuck in repeated code sequences where one or multiple threads always unload inside a lock
		// this was seen in Mario Party 10 during early boot where several OSLockMutex operations would align in such a way that one thread would never successfully acquire the lock
		if (s_lehmer_lcg[coreIndex] == 0)
			s_lehmer_lcg[coreIndex] = 12345;
		hCPU->remainingCycles += (s_lehmer_lcg[coreIndex] & 0x7F);
		s_lehmer_lcg[coreIndex] = (uint32)((uint64)s_lehmer_lcg[coreIndex] * 279470273ull % 0xfffffffbull);
	}

	OSThread_t* __OSGetNextRunableThread(uint32 coreIndex)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		// pick thread, then remove from run queue
		OSThreadQueue* runQueue = g_coreRunQueue.GetPtr() + coreIndex;

		OSThread_t* threadItr = runQueue->head.GetPtr();
		OSThread_t* selectedThread = nullptr;
		if (!threadItr)
			return nullptr;
		if (s_holdThreads.load(std::memory_order_relaxed)) [[unlikely]]
		{
			while (threadItr && !__OSMayRunWhileHeld(threadItr))
				threadItr = threadItr->linkRun[coreIndex].next.GetPtr();
			if (!threadItr)
				return nullptr;
		}
		selectedThread = threadItr;

		while (threadItr)
		{
			if (threadItr->effectivePriority < selectedThread->effectivePriority && (!s_holdThreads.load(std::memory_order_relaxed) || __OSMayRunWhileHeld(threadItr)))
				selectedThread = threadItr;
			threadItr = threadItr->linkRun[coreIndex].next.GetPtr();
		}

		ecd_assert_debug(selectedThread->state == OSThread_t::THREAD_STATE::STATE_READY);

		__OSRemoveThreadFromRunQueues(selectedThread);
		selectedThread->state = OSThread_t::THREAD_STATE::STATE_RUNNING;

		return selectedThread;
	}

    void __OSDeleteAllActivePPCThreads()
    {
        __OSLockScheduler();
        while(activeThreadCount > 0)
        {
            MEMPTR<OSThread_t> t{activeThread[0]};
            t->state = OSThread_t::THREAD_STATE::STATE_NONE;
            __OSDeactivateThread(t.GetPtr());
        }
        __OSUnlockScheduler();
    }

	// state_probe=N logs every N seconds what each thread is doing, to see how often a game could be saved
	static void __OSProbeThreads()
	{
		static const sint64 s_period = PerfLog::Tunable("state_probe", 0);
		static uint64 s_next = 0;
		if (s_period <= 0)
			return;
		const uint64 now = PerfHint::NowNs();
		if (now < s_next)
			return;
		s_next = now + (uint64)s_period * 1'000'000'000;
		std::string text;
		uint32 inGame = 0, inSystem = 0, nested = 0, running = 0;
		__OSLockScheduler();
		for (auto& [thread, host] : s_threadToFiber)
		{
			const OSThread_t::THREAD_STATE state = thread->state;
			if (state == OSThread_t::THREAD_STATE::STATE_NONE || state == OSThread_t::THREAD_STATE::STATE_MORIBUND)
				continue;
			const uint32 address = thread->context.srr0;
			const uint32 opcode = address ? memory_readU32(address) : 0;
			const bool system = (opcode >> 26) == 1;
			if (state == OSThread_t::THREAD_STATE::STATE_RUNNING) running++;
			else if (host->ppcInstance.callbackDepth) nested++;
			else if (system) inSystem++;
			else inGame++;
			text += fmt::format("\n  {:08x} {} state {} depth {} at {:08x} {}", memory_getVirtualOffsetFromPointer(thread),
				thread->threadName ? thread->threadName.GetPtr() : "-", (uint32)state, host->ppcInstance.callbackDepth, address,
				system ? osLib_getFunctionName(opcode & 0xFFFF) : "");
		}
		__OSUnlockScheduler();
		ecdLog_log(LogType::Force, "StateProbe: in game {} in system {} nested {} running {}{}", inGame, inSystem, nested, running, text);
	}

	void __OSCheckSystemEvents()
	{
		__OSProbeThreads();
		// AX update
		snd_core::AXOut_update();
		// alarm update
		coreinit::alarm_update();
		// nfp update
		nnNfp_update();
	}

	Fiber* g_idleLoopFiber[3]{};

	// set while the main core's idle loop sleeps; a new alarm that is due sooner than the one it went to sleep for
	// wakes it (see coreinit_Alarm.cpp), or e.g. a vsync alarm set by another core would fire up to idle_wait_max_us late
	static std::atomic<bool> s_mainCoreIdleSleeping{false};

	void __OSWakeIdleMainCore()
	{
		s_emucoredNews[1].count.fetch_add(1);
		static const bool kEnabled = PerfLog::Tunable("idle_alarm_wake", 1) != 0;
		if (kEnabled && s_mainCoreIdleSleeping.load(std::memory_order_acquire))
			g_coreRunQueueThreadCount[1].wakeWaiters();
	}

	// how long the main core's idle loop may sleep: until the next alarm, at most idle_wait_max_us (0 = always spin).
	// Sleeping every time it ran out of work cost frames on the Retroid Pocket 5 (SM3DW 59.9 -> 53.2 fps, 1% low
	// 48.7 -> 26.9): short hand-offs between threads paid the wake-up, and the lower load let the governor drop clocks.
	// So the loop only sleeps when the core has slack (see __OSIdleSleepGate). 100 us
	// rather than 500: NSMBU on the RP5 1% low 47 instead of 44 (49 always spinning), same CPU
	static std::chrono::microseconds __OSIdleWaitTimeout()
	{
		static const uint64 kMaxUs = (uint64)PerfLog::Tunable("idle_wait_max_us", 100);
		// paused from the menu: nothing of the game runs, so spinning would only keep a host core at 100%.
		// 5 ms keeps alarms and system events going; resuming makes threads runnable, which ends the wait at once
		if (s_activeThreadsSuspended.load(std::memory_order_relaxed))
			return std::chrono::microseconds(5000);
		uint64 soonest = OSHostAlarm_GetSoonestAlarmTick();
		uint64 now = coreinit::OSGetTime();
		if (soonest <= now)
			return std::chrono::microseconds(0);
		uint64 untilAlarm = soonest - now;
		if (untilAlarm >= (uint64)EspressoTime::GetTimerClock()) // a second or more away (or no alarm at all)
			return std::chrono::microseconds(kMaxUs);
		uint64 untilAlarmUs = untilAlarm * 1000000ULL / EspressoTime::GetTimerClock();
		return std::chrono::microseconds(std::min(untilAlarmUs, kMaxUs));
	}

	// Decides when the main core's idle loop may sleep instead of spinning. A game capped at its frame rate with time
	// to spare (Splatoon on the AYN Odin 3: GPU 20% busy) kept a host core at 100% only to spin. Even then sleeping
	// can cost 2-3 fps of 1% low (the wake-up). It is allowed when both hold:
	// - the core was idle most of the last window: a game that needs the core (SM3DW on the RP5) keeps spinning, so neither
	//   wake-ups nor lower clocks slow it down. With "Power saving" on idle_sleep_min_pct are enough, otherwise it takes
	//   idle_sleep_auto_pct, where sleeping costs no frames: Deus Ex at 30 fps draws a third less from the battery
	// - this idle stretch has lasted idle_spin_us: short hand-offs between threads still find the core spinning
	// Measured at 60 fps with it on (always spinning -> these defaults, sleeping up to 500 us): Splatoon on the Odin 3
	// 6.7 -> 4.8 W, CPU 144 -> 120%, 1% low 56.5 -> 54.6; NSMBU on the RP5 CPU 147 -> 131%, 1% low 49 -> 47 (100 us);
	// SM3DW on the RP5 and the POCO X6 Pro never sleeps, so it is unchanged. Lower values cost
	// SM3DW's 1% low on the RP5 (60%: 51 -> 40-45; 75%: 51 -> 39-45); a 200 us spin cost Splatoon's (51.5)
	struct __OSIdleSleepGate
	{
		static constexpr uint64 kWindowNs = 250'000'000;
		uint64 spinNs = (uint64)PerfLog::Tunable("idle_spin_us", 2000) * 1000;
		uint64 minPct = (uint64)PerfLog::Tunable("idle_sleep_min_pct", 80);
		uint64 autoPct = (uint64)PerfLog::Tunable("idle_sleep_auto_pct", 90); // over 100: never
		sint64 enabledOverride = PerfLog::Tunable("save_battery", -1);
		uint64 idleSinceNs;
		uint64 windowStartNs;
		uint64 windowIdleNs = 0;
		bool slack = false;

		explicit __OSIdleSleepGate(uint64 nowNs) : idleSinceNs(nowNs), windowStartNs(nowNs) {}

		// read once per window, so turning the setting on or off applies to the running game
		bool Enabled() const { return enabledOverride < 0 ? GetConfig().save_battery.GetValue() : enabledOverride != 0; }

		// idle time of the current stretch that falls inside the current window
		uint64 IdleInWindow(uint64 nowNs) const { return nowNs - std::max(idleSinceNs, windowStartNs); }

		void OnThreadRuns(uint64 nowNs) { windowIdleNs += IdleInWindow(nowNs); }
		void OnIdleAgain(uint64 nowNs) { idleSinceNs = nowNs; }

		bool MaySleep(uint64 nowNs)
		{
			if (nowNs - windowStartNs >= kWindowNs)
			{
				const uint64 idle = windowIdleNs + IdleInWindow(nowNs);
				slack = idle * 100 >= (Enabled() ? minPct : autoPct) * (nowNs - windowStartNs);
				windowStartNs = nowNs;
				windowIdleNs = 0;
			}
			return slack && nowNs - idleSinceNs >= spinNs;
		}
	};

	// Rests until something changed for the core after <seen> was read, or for about 100 us.
	static void EmuCoreD_Rest(uint32 core, uint32 seen)
	{
		const std::atomic<uint32>& news = s_emucoredNews[core].count;
		// without the timer's event stream WFE could stop for much longer
		static const bool s_enabled = PerfLog::Tunable("idle_rest", 1) != 0 && (getauxval(AT_HWCAP) & (1ul << 2 /* HWCAP_EVTSTRM */)) != 0;
		if (!s_enabled)
			return;
		uint64 start, clock, time;
		__asm__ volatile("mrs %0, cntvct_el0; mrs %1, cntfrq_el0" : "=r"(start), "=r"(clock));
		const uint64 now = coreinit::OSGetTime(), alarm = OSHostAlarm_GetSoonestAlarmTick();
		if (alarm <= now)
			return;
		const uint64 timerClock = (uint64)EspressoTime::GetTimerClock();
		if (alarm - now < timerClock / 1000000 * 150)
		{
			const uint64 wait = (alarm - now) * clock / timerClock;
			do
			{
				if (news.load(std::memory_order_acquire) != seen)
					return;
				__asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(time) :: "memory");
			} while (time - start < wait);
			return;
		}
		do
		{
			uint32 count;
			__asm__ volatile("ldaxr %w0, [%1]" : "=r"(count) : "r"(&news) : "memory");
			if (count != seen)
			{
				__asm__ volatile("clrex" ::: "memory");
				return;
			}
			__asm__ volatile("wfe; mrs %0, cntvct_el0" : "=r"(time) :: "memory"); // also ends for events that mean nothing here
		} while (time - start < clock / 10000);
	}

	// a place in the game which looks at something again and again
	struct alignas(64) EmuCoreDLoop
	{
		uint32 caller, stack;
		uint64 since, last;
	};

	// Rests when the loop has been going for a while (100 us) without the core having anything else to do.
	// <news>: s_emucoredNews of the core, read before the game got its answer
	static bool EmuCoreD_RestInLoop(EmuCoreDLoop& loop, PPCInterpreter_t* hCPU, uint32 core, uint32 news)
	{
		static const uint64 s_restAfterUs = PerfLog::Tunable("yield_rest_us", 100); // 0 turns it off
		if (s_restAfterUs == 0)
			return false;
		uint64 now, clock;
		__asm__ volatile("mrs %0, cntvct_el0; mrs %1, cntfrq_el0" : "=r"(now), "=r"(clock));
		const bool goesOn = loop.caller == hCPU->spr.LR && loop.stack == hCPU->gpr[1] && now - loop.last <= clock / 200000;
		loop.last = now;
		if (!goesOn)
		{
			loop.caller = hCPU->spr.LR;
			loop.stack = hCPU->gpr[1];
			loop.since = now;
			return false;
		}
		if (now - loop.since < clock / 1000000 * s_restAfterUs)
			return false;
		EmuCoreD_Rest(core, news);
		__asm__ volatile("mrs %0, cntvct_el0" : "=r"(loop.last));
		return true;
	}

	uint32 EmuCoreD_CoreNews(PPCInterpreter_t* hCPU)
	{
		return s_emucoredNews[hCPU->spr.UPIR].count.load(std::memory_order_acquire);
	}

	// after the flip counters changed
	void EmuCoreD_NoteFlip()
	{
		for (EmuCoreDNews& news : s_emucoredNews)
			news.count.fetch_add(1);
	}

	// GX2GetSwapStatus: Darksiders II asks 12 million times per second until its picture is on the screen
	void EmuCoreD_LookedAtFlips(PPCInterpreter_t* hCPU, uint32 news)
	{
		static EmuCoreDLoop s_loops[Espresso::CORE_COUNT];
		const uint32 core = hCPU->spr.UPIR;
		if (!g_isMulticoreMode || !g_coreRunQueueThreadCount[core].isZero())
			return;
		if (EmuCoreD_RestInLoop(s_loops[core], hCPU, core, news))
			hCPU->remainingCycles = std::min<sint32>(hCPU->remainingCycles, 0); // the time is used up: let the scheduler look around
	}

	// OSYieldThread called by the game. Threads wait for each other in loops that only yield and look at a variable
	// (Ninja Gaiden 3 keeps a whole core busy with it). When nobody else is there to run, the core need not go through
	// the scheduler for that; and after 100 us of it the loop rests between the looks until something happens.
	static void EmuCoreD_GuestYield()
	{
		static EmuCoreDLoop s_loops[Espresso::CORE_COUNT];
		static const bool s_quick = PerfLog::Tunable("quick_yield", 1) != 0;

		PPCInterpreter_t* hCPU = PPCInterpreter_getCurrentInstance();
		const uint32 core = hCPU->spr.UPIR;
		const uint32 news = s_emucoredNews[core].count.load();
		const OSThread_t* thread = OSGetCurrentThread();
		// the main core also has to look after alarms and the like, which the scheduler does
		if (s_quick && g_isMulticoreMode && core != 1 && g_coreRunQueueThreadCount[core].isZero() && sSchedulerActive.load(std::memory_order_relaxed) &&
			!s_holdThreads.load() && thread->suspendCounter == 0 && thread->requestFlags == OSThread_t::REQUEST_FLAG_NONE)
			hCPU->remainingCycles = std::max<sint32>(hCPU->remainingCycles, ppcThreadQuantum);
		else
			OSYieldThread();
		if (!g_isMulticoreMode || hCPU != PPCInterpreter_getCurrentInstance() || hCPU->spr.UPIR != core) // the thread may go on on another core
			return;
		EmuCoreD_RestInLoop(s_loops[core], hCPU, core, news);
	}

	uint64 EmuCoreD_ShortestWaitNs()
	{
		static const uint64 s_ns = PerfLog::Tunable("short_wait_us", 10) * 1000;
		return s_ns;
	}

	// idle fiber per core if no thread is runnable
	// this is necessary since we can't block in __OSThreadSwitchToNext() (__OSStoreThread + thread switch must happen inside same scheduler lock)
	void __OSThreadCoreIdle(void* unusedParam)
	{
		bool isMainCore = g_isMulticoreMode == false || __OSAssignedCoreIndex() == 1;
		sint32 coreIndex = __OSAssignedCoreIndex();
		// time in this loop is idle time of the host thread for the ADPF hint session (util/helpers/PerformanceHint.h)
		const PerfHint::Role hintRole = (PerfHint::Role)std::clamp<sint32>(__OSAssignedCoreIndex(), 0, 2);
		uint64 idleSince = PerfHint::NowNs();
		__OSIdleSleepGate sleepGate(idleSince);
		__OSUnlockScheduler();
		while (true)
		{
			// every core, not only those that wait below: in a paused game no thread runs that would notice the end
			if (!sSchedulerActive.load(std::memory_order::relaxed)) [[unlikely]]
				Fiber::Switch(*__OSSchedulerFiber()); // switch back to original thread to exit
			const uint32 news = s_emucoredNews[1].count.load();
			if (!g_coreRunQueueThreadCount[coreIndex].isZero()) // avoid hammering the lock on the main core if there is no runable thread
			{
				__OSLockScheduler();
				OSThread_t* nextThread = __OSGetNextRunableThread(coreIndex);
				if (nextThread)
				{
					ecd_assert_debug(nextThread->state == OSThread_t::THREAD_STATE::STATE_RUNNING);
					const uint64 runNs = PerfHint::NowNs();
					PerfHint::AddIdleNs(hintRole, runNs - idleSince);
					sleepGate.OnThreadRuns(runNs);
					__OSSwitchToThreadFiber(nextThread, coreIndex);
					idleSince = PerfHint::NowNs();
					sleepGate.OnIdleAgain(idleSince);
				}
				__OSUnlockScheduler();
				if (!nextThread && s_holdThreads.load(std::memory_order_relaxed)) [[unlikely]]
					std::this_thread::sleep_for(std::chrono::microseconds(100)); // all that could run is held
			}
			if (isMainCore)
			{
				__OSCheckSystemEvents();
				if(g_isMulticoreMode == false)
					coreIndex = (coreIndex + 1) % 3;
				else if (g_coreRunQueueThreadCount[coreIndex].isZero())
				{
					// nothing to run: when the core has slack (or the game is paused), sleep until a thread becomes
					// runnable instead of spinning. The timeout keeps alarms, audio (every ~3 ms) and amiibo polling
					// going; it is short enough not to delay them noticeably.
					if (s_activeThreadsSuspended.load(std::memory_order_relaxed) || sleepGate.MaySleep(PerfHint::NowNs()))
					{
						// the flag goes up before the deadline is read: an alarm set after that read wakes the wait
						s_mainCoreIdleSleeping.store(true, std::memory_order_seq_cst);
						const auto timeout = __OSIdleWaitTimeout();
						if (timeout.count() > 0)
							g_coreRunQueueThreadCount[coreIndex].waitUntilNonZeroFor(timeout);
						s_mainCoreIdleSleeping.store(false, std::memory_order_relaxed);
					}
					else
						EmuCoreD_Rest(1, news);
				}
			}
			else
			{
				// wait for semaphore (only in multicore mode)
				g_coreRunQueueThreadCount[__OSAssignedCoreIndex()].waitUntilNonZero();
			}
		}
	}

	void __OSThreadSwitchToNext(SwitchReason reason)
	{
		ecd_assert_debug(__OSHasSchedulerLock());

		OSHostThread* hostThread = (OSHostThread*)Fiber::GetFiberPrivateData();
        ecd_assert_debug(hostThread);

		//if (ppcInterpreterCurrentInstance)
		//	debug_printf("Core %d store thread %08x (t = %d)\n", hostThread->ppcInstance.sprNew.UPIR, memory_getVirtualOffsetFromPointer(hostThread->thread), __OSAssignedCoreIndex());

		// store context of current thread
		__OSStoreThread(OSGetCurrentThread(), &hostThread->ppcInstance, __OSKeepsItsTurn(hostThread, reason));
		ecd_assert_debug(PPCInterpreter_getCurrentInstance() == nullptr);

		if (!sSchedulerActive.load(std::memory_order::relaxed))
		{
			__OSUnlockScheduler();
			Fiber::Switch(*__OSSchedulerFiber()); // switch back to original thread entry for it to exit
		}
		// choose core
		static uint32 _coreCounter = 0;

		sint32 coreIndex;
		if (g_isMulticoreMode)
			coreIndex = __OSAssignedCoreIndex();
		else
		{
			coreIndex = _coreCounter;
			_coreCounter = (_coreCounter + 1) % 3;
		}

		// if main thread then dont forget to do update checks
		bool isMainThread = g_isMulticoreMode == false || __OSAssignedCoreIndex() == 1;

		// find next thread to run
		// for main thread we force switching to the idle loop since it calls __OSCheckSystemEvents()
		if(isMainThread)
			Fiber::Switch(*g_idleLoopFiber[__OSAssignedCoreIndex()]);
		else if (OSThread_t* nextThread = __OSGetNextRunableThread(coreIndex))
		{
			ecd_assert_debug(nextThread->state == OSThread_t::THREAD_STATE::STATE_RUNNING);
			__OSSwitchToThreadFiber(nextThread, coreIndex);
		}
		else
		{
			Fiber::Switch(*g_idleLoopFiber[__OSAssignedCoreIndex()]);
		}

		ecd_assert_debug(__OSHasSchedulerLock());	
		ecd_assert_debug(g_isMulticoreMode == false || hostThread->selectedCore == __OSAssignedCoreIndex());

		// received next time slice, load self again
		__OSLoadThread(hostThread->m_thread, &hostThread->ppcInstance, hostThread->selectedCore);
		__OSThreadStartTimeslice(hostThread->m_thread, &hostThread->ppcInstance);
	}

	static void __OSFinishRestoredCondWait(OSHostThread* host);

#ifdef __arm64__
	void __OSFiberThreadEntry(uint32 _high, uint32 _low)
	{
		uint64 _thread = (uint64) _high << 32 | _low;
#else
	void __OSFiberThreadEntry(void* _thread)
	{
#endif
		OSHostThread* hostThread = (OSHostThread*)_thread;

		ConfigureHostFloatingPointEnvironment();

		PPCInterpreter_t* hCPU = &hostThread->ppcInstance;
		__OSLoadThread(hostThread->m_thread, hCPU, hostThread->selectedCore);
		__OSThreadStartTimeslice(hostThread->m_thread, &hostThread->ppcInstance);
		if (hostThread->condLockCount != 0) [[unlikely]]
			__OSFinishRestoredCondWait(hostThread);
		__OSUnlockScheduler(); // lock is always held when switching to a fiber, so we need to unlock it here
		while (true)
		{
			hostThread->contextIsAll = false;
			if (hCPU->remainingCycles > 0)
			{
				// try to enter recompiler immediately
				PPCRecompiler_attemptEnterWithoutRecompile(hCPU, hCPU->instructionPointer);
				// keep executing as long as there are cycles left
				while ((--hCPU->remainingCycles) >= 0)
					PPCInterpreterSlim_executeInstruction(hCPU);
			}

			// reset reservation
			hCPU->reservedMemAddr = 0;
			hCPU->reservedMemValue = 0;

			// reschedule
			__OSLockScheduler();
			hostThread->contextIsAll = true;
			__OSThreadSwitchToNext(SwitchReason::SliceEnded);
			__OSUnlockScheduler();
		}
	}

	#include <unistd.h>
	#include <sys/prctl.h>

	std::vector<pid_t> g_schedulerThreadIds;
	std::mutex g_schedulerThreadIdsLock;

	std::vector<pid_t>& OSGetSchedulerThreadIds()
	{
		std::lock_guard schedulerThreadIdsLockGuard(g_schedulerThreadIdsLock);
		return g_schedulerThreadIds;
	}

	void OSSchedulerCoreEmulationThread(void* _assignedCoreIndex)
	{
		SetThreadName(fmt::format("OSSched[core={}]", (uintptr_t)_assignedCoreIndex).c_str());
		__OSSetAssignedCoreIndex((sint32)(uintptr_t)_assignedCoreIndex);
		// fast_cores bit 0: keep the PPC core threads off the slowest CPU cluster
		if (PerfLog::Tunable("fast_cores", 0) & 1)
			ecdLog_log(LogType::Force, "OSSched[core={}]: pinned to {} fast CPUs", __OSAssignedCoreIndex(), PinCurrentThreadToFastCores());
		// cpu_mask_ppc / cpu_mask_ppc<N> (decimal bit mask of host CPUs): affinity experiments per emulated core. By default
		// the emulated cores stay off the little cluster (big_cores=0 turns that off): the scheduler put them on the A55 of
		// the Retroid Pocket 5 often enough that Spider-Man 2 ran at 34.8 fps with 263% CPU against 38.2 fps with 192% held
		// on cpu 4-7; no change on the POCO X6 Pro, and nothing is pinned on CPUs without a little cluster (Odin 3)
		{
			uint64 mask = (uint64)PerfLog::Tunable(fmt::format("cpu_mask_ppc{}", __OSAssignedCoreIndex()), PerfLog::Tunable("cpu_mask_ppc", 0));
			const sint64 sbOverride = PerfLog::Tunable("save_battery", -1);
			const bool saveBattery = sbOverride < 0 ? GetConfig().save_battery.GetValue() : sbOverride != 0;
			if (mask == 0 && saveBattery && PerfLog::Tunable("save_battery_no_prime", 1) != 0)
				mask = GetSaveBatteryCoreMask();
			if (mask == 0 && PerfLog::Tunable("big_cores", 1) != 0)
				mask = GetBigCoreMask();
			if (mask && PinCurrentThreadToCpuMask(mask))
				ecdLog_log(LogType::Force, "OSSched[core={}]: pinned to CPU mask {:#x}", __OSAssignedCoreIndex(), mask);
		}
		// with the normal priority Android gives the CPU to other threads for 5 to 20 ms at a time
		RaiseCurrentThreadPriority((int)PerfLog::Tunable("core_nice", -6));
		PerfHint::RegisterCurrentThread((PerfHint::Role)std::clamp<sint32>(__OSAssignedCoreIndex(), 0, 2));

		ConfigureHostFloatingPointEnvironment();

		if (g_gdbstub)
		{
			// need to allow the GDBStub to attach to our thread
			prctl(PR_SET_DUMPABLE, (unsigned long)1);
			prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY);
		}

		pid_t tid = gettid();
		{
			std::lock_guard schedulerThreadIdsLockGuard(g_schedulerThreadIdsLock);
			g_schedulerThreadIds.emplace_back(tid);
		}

		__OSSetSchedulerFiber(Fiber::PrepareCurrentThread());

		// create scheduler idle fiber and switch to it
		g_idleLoopFiber[__OSAssignedCoreIndex()] = new Fiber(__OSThreadCoreIdle, nullptr, nullptr);
		ecd_assert_debug(PPCInterpreter_getCurrentInstance() == nullptr);
		__OSLockScheduler();
		Fiber::Switch(*g_idleLoopFiber[__OSAssignedCoreIndex()]);
		// returned from scheduler loop, exit thread
		ecd_assert_debug(!__OSHasSchedulerLock());
	}

	std::vector<std::thread::native_handle_type> g_schedulerThreadHandles;

	std::vector<std::thread::native_handle_type>& OSGetSchedulerThreads()
	{
		return g_schedulerThreadHandles;
	}

	// starts PPC core emulation
	void OSSchedulerBegin(sint32 numCPUEmulationThreads)
	{
		std::unique_lock _lock(sSchedulerStateMtx);
		if (sSchedulerActive.exchange(true))
			return;
		ecd_assert_debug(numCPUEmulationThreads == 1 || numCPUEmulationThreads == 3);
		g_isMulticoreMode = numCPUEmulationThreads > 1;
		if (numCPUEmulationThreads == 1)
			sSchedulerThreads.emplace_back(OSSchedulerCoreEmulationThread, (void*)0);
		else if (numCPUEmulationThreads == 3)
		{
			for (size_t i = 0; i < 3; i++)
				sSchedulerThreads.emplace_back(OSSchedulerCoreEmulationThread, (void*)i);
		}
		else
			ecd_assert_debug(false);
		for (auto& it : sSchedulerThreads)
			g_schedulerThreadHandles.emplace_back(it.native_handle());
	}

    // shuts down all scheduler host threads and deletes all fibers and ppc threads
	void OSSchedulerEnd()
	{
		std::unique_lock _lock(sSchedulerStateMtx);
		sSchedulerActive.store(false);
		for (size_t i = 0; i < Espresso::CORE_COUNT; i++)
			s_emucoredNews[i].count.fetch_add(1), g_coreRunQueueThreadCount[i].increment(); // make sure to wake up cores if they are paused and waiting for runnable threads
		// wait for threads to stop execution
		for (auto& threadItr : sSchedulerThreads)
			threadItr.join();
		sSchedulerThreads.clear();
		g_schedulerThreadHandles.clear();
		{
			std::lock_guard schedulerThreadIdsLockGuard(g_schedulerThreadIdsLock);
			g_schedulerThreadIds.clear();
		}
		// clean up all fibers
		for (auto& it : g_idleLoopFiber)
		{
			delete it;
			it = nullptr;
		}
		for (auto& it : s_threadToFiber)
		{
			OSHostThread* hostThread = it.second;
			delete hostThread;
		}
		s_threadToFiber.clear();
	}

	bool OSIsSchedulerActive()
	{
		return sSchedulerActive;
	}

	CafeStaticVar<OSThread_t, PPC_CORE_COUNT> s_defaultThreads{coreinit::g_coreinitStaticData};
	CafeStaticVar<uint8, PPC_CORE_COUNT * 1024 * 1024> s_stack{coreinit::g_coreinitStaticData};

	OSThread_t* OSGetDefaultThread(sint32 coreIndex)
	{
		if (coreIndex < 0 || coreIndex >= PPC_CORE_COUNT)
			return nullptr;
		return s_defaultThreads.GetPtr() + coreIndex;
	}

	void* OSGetDefaultThreadStack(sint32 coreIndex, uint32& size)
	{
		if (coreIndex < 0 || coreIndex >= PPC_CORE_COUNT)
			return nullptr;
		size = 1024 * 1024;
		return s_stack.GetPtr() + coreIndex * size;
	}

	void OSInitThreadQueue(OSThreadQueue* threadQueue)
	{
		threadQueue->head = nullptr;
		threadQueue->tail = nullptr;
		threadQueue->userData = nullptr;
		threadQueue->ukn0C = 0;
	}
	
	void OSInitThreadQueueEx(OSThreadQueue* threadQueue, void* userData)
	{
		threadQueue->head = nullptr;
		threadQueue->tail = nullptr;
		threadQueue->userData = userData;
		threadQueue->ukn0C = 0;
	}
	
	/* Thread terminator threads (for calling thread deallocators) */
	struct TerminatorThread 
	{
		struct DeallocatorQueueEntry
		{
			DeallocatorQueueEntry() = default;
			DeallocatorQueueEntry(OSThread_t* thread, MEMPTR<void> stack, MEMPTR<void> deallocatorFunc) : thread(thread), stack(stack), deallocatorFunc(deallocatorFunc) {};

			OSThread_t* thread{};
			MEMPTR<void> stack;
			MEMPTR<void> deallocatorFunc;
		};

		CafeStaticVar<OSThread_t> terminatorThread{coreinit::g_coreinitStaticData};
		CafeStaticVar<uint8, 16 * 1024> threadStack{coreinit::g_coreinitStaticData};
		CafeStaticVar<char, 64> threadName{coreinit::g_coreinitStaticData};
		CafeStaticVar<OSSemaphore> semaphoreQueuedDeallocators{coreinit::g_coreinitStaticData};
		ConcurrentQueue<DeallocatorQueueEntry> queueDeallocators;
	};

	TerminatorThread s_terminatorThreads[PPC_CORE_COUNT];

	void __OSTerminatorThreadFunc(PPCInterpreter_t* hCPU)
	{
		uint32 coreIndex = OSGetCoreId();
		while (OSWaitSemaphore(s_terminatorThreads[coreIndex].semaphoreQueuedDeallocators.GetPtr()))
		{
			TerminatorThread::DeallocatorQueueEntry queueEntry;
			s_terminatorThreads[coreIndex].queueDeallocators.pop(queueEntry);
			PPCCoreCallback(queueEntry.deallocatorFunc, queueEntry.thread, queueEntry.stack);
		}
		osLib_returnFromFunction(hCPU, 0);
	}

	/* quick saves */

	// The system function a thread is in, or nothing if it is in the game's own code
	static std::string __OSSystemFunctionOf(OSThread_t* thread)
	{
		const uint32 address = thread->context.srr0;
		const uint32 opcode = address ? memory_readU32(address) : 0;
		return (opcode >> 26) == 1 ? osLib_getFunctionName(opcode & 0xFFFF) : std::string();
	}

	// The threads of the system itself: one host function that waits for work in a loop
	static bool __OSIsSystemLoop(OSThread_t* thread)
	{
		const MPTR entry = thread->entrypoint.GetMPTR();
		return entry != MPTR_NULL && (memory_readU32(entry) >> 26) == 1;
	}

	enum class RestoredBy
	{
		Nothing, // it has to go on first
		Context, // continues from its registers
		CallAgain, // the system function runs once more from its beginning
		Cond, // goes on waiting for a signal, then takes the mutex
		CondMutex, // got the signal and waits for the mutex
		Skip, // the function has done its work; the thread only waits to be resumed
		Done, // the function has done its work and only slows the game down; the thread goes on behind it
	};

	// What has to be done to bring back this thread
	static RestoredBy __OSHowToRestore(OSThread_t* thread, OSHostThread* host)
	{
		using STATE = OSThread_t::THREAD_STATE;
		const STATE state = thread->state;
		if (state == STATE::STATE_NONE || state == STATE::STATE_MORIBUND)
			return RestoredBy::Context; // ended, nothing of it runs any more
		if (state == STATE::STATE_RUNNING || host->ppcInstance.callbackDepth != 0)
			return RestoredBy::Nothing;
		if (state == STATE::STATE_READY && host->condLockCount != 0)
			return RestoredBy::CondMutex;
		if (state == STATE::STATE_READY && host->contextIsAll)
			return RestoredBy::Context;
		const std::string function = __OSSystemFunctionOf(thread);
		if (state == STATE::STATE_READY)
		{
			// these try again and again and may never succeed while the others are held
			static const std::unordered_set<std::string_view> s_tryAgain{"coreinit.OSYieldThread", "coreinit.OSAcquireSpinLock", "coreinit.OSTryAcquireSpinLockWithTimeout",
				"coreinit.OSUninterruptibleSpinLock_Acquire", "coreinit.OSUninterruptibleSpinLock_TryAcquireWithTimeout", "coreinit.MPWaitTaskQ", "coreinit.MPWaitTaskQWithTimeout", "coreinit.MPTermTaskQ"};
			if (s_tryAgain.contains(function))
				return RestoredBy::CallAgain;
			if (function == "coreinit.OSSuspendThread" && thread->suspendCounter > 0)
				return RestoredBy::Skip;
			return RestoredBy::Nothing;
		}
		if (function == "coreinit.OSWaitCond" || function == "coreinit.OSFastCond_Wait")
		{
			const uint32 cond = _swapEndianU32(thread->context.gpr[3]);
			const bool waitsForSignal = thread->currentWaitQueue.GetMPTR() == cond + offsetof(OSCond, threadQueue);
			return waitsForSignal ? RestoredBy::Cond : RestoredBy::CondMutex;
		}
		if (function == "gx2.GX2SwapScanBuffers" && GX2::EmuCoreD_IsFlipQueue(thread->currentWaitQueue.GetPtr()))
			return RestoredBy::Done; // the frame is on its way, calling it again would send another
		if (thread->context.srr0 == thread->entrypoint.GetMPTR() && __OSIsSystemLoop(thread))
			return RestoredBy::CallAgain;
		static const std::unordered_set<std::string_view> s_waits{"coreinit.OSSleepTicks", "coreinit.OSWaitEvent", "coreinit.OSWaitEventWithTimeout", "coreinit.OSReceiveMessage",
			"coreinit.OSSendMessage", "coreinit.OSLockMutex", "coreinit.OSFastMutex_Lock", "coreinit.OSWaitSemaphore", "coreinit.OSWaitRendezvous", "coreinit.OSSleepThread",
			"coreinit.OSJoinThread", "coreinit.OSGetAlarmFromQueue", "coreinit.OSWaitAlarm", "coreinit.MPWaitTaskQ", "coreinit.__ghsLock", "coreinit.__ghs_flock_file", "coreinit.__ghs_mtx_lock",
			"gx2.GX2WaitForVsync", "gx2.GX2WaitForFlip", "gx2.GX2DrawDone", "gx2.GX2WaitTimeStamp"};
		return s_waits.contains(function) ? RestoredBy::CallAgain : RestoredBy::Nothing;
	}

	static bool __OSMayRunWhileHeld(OSThread_t* thread)
	{
		const auto host = s_threadToFiber.find(thread);
		if (host == s_threadToFiber.end() || __OSIsSystemLoop(thread))
			return true;
		return host->second->ppcInstance.callbackDepth != 0 || __OSHowToRestore(thread, host->second) == RestoredBy::Nothing;
	}

	void EmuCoreD_KeepCondLockCount(int lockCount)
	{
		static_cast<OSHostThread*>(Fiber::GetFiberPrivateData())->condLockCount = lockCount;
	}

	void EmuCoreD_HoldGuestThreads(bool hold)
	{
		__OSLockScheduler();
		s_holdThreads.store(hold);
		for (size_t i = 0; i < Espresso::CORE_COUNT; i++)
			s_emucoredNews[i].count.fetch_add(1), g_coreRunQueueThreadCount[i].wakeWaiters();
		__OSUnlockScheduler();
	}

	bool EmuCoreD_GuestThreadsAtRest(std::string* whoIsNot)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		for (OSThread_t* thread : __currentCoreThread)
		{
			if (!thread)
				continue;
			if (whoIsNot)
				*whoIsNot = fmt::format("{:08x} runs", memory_getVirtualOffsetFromPointer(thread));
			return false;
		}
		for (auto& [thread, host] : s_threadToFiber)
		{
			if (__OSHowToRestore(thread, host) != RestoredBy::Nothing)
				continue;
			if (whoIsNot)
				*whoIsNot = fmt::format("{:08x} {} state {} depth {} in {}", memory_getVirtualOffsetFromPointer(thread), thread->threadName ? thread->threadName.GetPtr() : "-",
					(uint32)(OSThread_t::THREAD_STATE)thread->state, host->ppcInstance.callbackDepth, __OSSystemFunctionOf(thread));
			return false;
		}
		return true;
	}

	bool EmuCoreD_NoGuestThreadRuns()
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		return !__currentCoreThread[0] && !__currentCoreThread[1] && !__currentCoreThread[2];
	}

	// The second half of OSWaitCond or OSFastCond_Wait for a thread that a quick save has put back into it
	static void __OSFinishRestoredCondWait(OSHostThread* host)
	{
		PPCInterpreter_t* hCPU = &host->ppcInstance;
		const sint32 lockCount = std::exchange(host->condLockCount, 0);
		if (__OSSystemFunctionOf(host->m_thread) == "coreinit.OSWaitCond")
		{
			OSMutex* mutex = MEMPTR<OSMutex>(hCPU->gpr[4]).GetPtr();
			host->condLockCount = lockCount; // in case it is saved again while it waits here
			OSLockMutexInternal(mutex);
			mutex->lockCount = lockCount;
		}
		else
		{
			OSFastMutex* mutex = MEMPTR<OSFastMutex>(hCPU->gpr[4]).GetPtr();
			host->condLockCount = lockCount;
			__OSUnlockScheduler();
			OSFastMutex_Lock(mutex);
			mutex->lockCount = lockCount;
			__OSLockScheduler();
		}
		host->condLockCount = 0;
		hCPU->instructionPointer = hCPU->spr.LR;
	}

	// The guest's memory is part of the save and has already been given back when this runs
	void EmuCoreD_GuestThreadsState(StateStream& stream)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		stream.Section("threads");
		stream.Value(ppcThreadQuantum);
		stream.Value(s_lehmer_lcg);
		sint32 count = activeThreadCount;
		stream.Value(count);
		if (stream.Loading())
		{
			if (!stream.Ok() || count < 0 || count > (sint32)std::size(activeThread))
				return stream.Fail("too many threads");
			for (auto& [thread, host] : s_threadToFiber)
				delete host;
			s_threadToFiber.clear();
			EmuCoreD_ForgetMutexWaiters();
			srwlock_activeThreadList.LockWrite();
			activeThreadCount = count;
			srwlock_activeThreadList.UnlockWrite();
		}
		for (sint32 i = 0; i < count && stream.Ok(); i++)
		{
			MPTR address = activeThread[i];
			OSThread_t* thread = stream.Loading() ? nullptr : MEMPTR<OSThread_t>(address).GetPtr();
			OSHostThread* host = thread ? s_threadToFiber.at(thread) : nullptr;
			RestoredBy how = host ? __OSHowToRestore(thread, host) : RestoredBy::Nothing;
			sint32 systemStack = host ? host->ppcInstance.systemStack : 0, condLockCount = host ? host->condLockCount : 0;
			stream.Value(address);
			stream.Value(how);
			stream.Value(systemStack);
			stream.Value(condLockCount);
			if (!stream.Loading() || !stream.Ok())
				continue;
			activeThread[i] = address;
			thread = MEMPTR<OSThread_t>(address).GetPtr();
			if (!thread || !thread->IsValidMagic())
				return stream.Fail("a thread is missing in the game's memory");
			host = new OSHostThread(thread);
			s_threadToFiber.emplace(thread, host);
			if (how == RestoredBy::Context)
				continue;
			thread->context.gpr[1] = _swapEndianU32(_swapEndianU32(thread->context.gpr[1]) + systemStack);
			if (how == RestoredBy::Cond || how == RestoredBy::CondMutex)
				host->condLockCount = condLockCount;
			if (how == RestoredBy::Skip || how == RestoredBy::Done)
				thread->context.srr0 = _swapEndianU32(thread->context.lr);
			if (how == RestoredBy::CallAgain || how == RestoredBy::CondMutex || how == RestoredBy::Done)
			{
				if (thread->state == OSThread_t::THREAD_STATE::STATE_WAITING && thread->currentWaitQueue)
					thread->currentWaitQueue->removeThread(thread, &thread->waitQueueLink);
				thread->currentWaitQueue = nullptr;
				thread->waitingForMutex = nullptr;
				thread->waitingForFastMutex = nullptr;
				thread->state = OSThread_t::THREAD_STATE::STATE_READY;
			}
		}
		for (uint32 core = 0; core < Espresso::CORE_COUNT && stream.Loading() && stream.Ok(); core++)
		{
			// the queues themselves lie in the game's memory
			sint32 waiting = 0;
			for (OSThread_t* thread = g_coreRunQueue.GetPtr()[core].head.GetPtr(); thread; thread = thread->linkRun[core].next.GetPtr())
				waiting++;
			while (!g_coreRunQueueThreadCount[core].isZero())
				g_coreRunQueueThreadCount[core].decrement();
			for (sint32 i = 0; i < waiting; i++)
				g_coreRunQueueThreadCount[core].increment();
		}
		for (sint32 i = 0; i < count && stream.Loading() && stream.Ok(); i++)
			__OSAddReadyThreadToRunQueue(MEMPTR<OSThread_t>(activeThread[i]).GetPtr());
		for (TerminatorThread& terminator : s_terminatorThreads)
			if (stream.Loading())
				terminator.queueDeallocators.clear();
	}

	// queue thread deallocation to run after current thread finishes
	// the termination threads run at a higher priority on the same core
	void __OSQueueThreadDeallocation(OSThread_t* thread)
	{
		uint32 coreIndex = OSGetCoreId();
		TerminatorThread::DeallocatorQueueEntry queueEntry(thread, thread->stackEnd, thread->deallocatorFunc);
		s_terminatorThreads[coreIndex].queueDeallocators.push(queueEntry);
		OSSignalSemaphoreInternal(s_terminatorThreads[coreIndex].semaphoreQueuedDeallocators.GetPtr(), false); // do not reschedule here! Current thread must not be interrupted otherwise deallocator will run too early
	}

	void __OSInitTerminatorThreads()
	{
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
		{
			s_terminatorThreads[i].queueDeallocators.clear();
			OSInitSemaphore(s_terminatorThreads[i].semaphoreQueuedDeallocators.GetPtr(), 0);
			sprintf(s_terminatorThreads[i].threadName.GetPtr(), "{SYS Thread Terminator Core %d}", i);
			OSCreateThreadType(s_terminatorThreads[i].terminatorThread.GetPtr(), RPLLoader_MakePPCCallable<__OSTerminatorThreadFunc>(), 0, nullptr, (uint8*)s_terminatorThreads[i].threadStack.GetPtr() + s_terminatorThreads[i].threadStack.GetByteSize(), (sint32)s_terminatorThreads[i].threadStack.GetByteSize(), 0, 1 << i, OSThread_t::THREAD_TYPE::TYPE_IO);
			OSSetThreadName(s_terminatorThreads[i].terminatorThread.GetPtr(), s_terminatorThreads[i].threadName.GetPtr());
			OSResumeThread(s_terminatorThreads[i].terminatorThread.GetPtr());
		}
	}

	CafeStaticVar<std::array<char, 64>, PPC_CORE_COUNT> _defaultThreadName{coreinit::g_coreinitStaticData};

	void __OSInitDefaultThreads()
	{
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
		{
			sprintf(_defaultThreadName[i].data(), "Default Core %d", i);
			OSThread_t* coreDefaultThread = coreinit::OSGetDefaultThread(i);
			uint32 stackSize;
			void* stackBase = coreinit::OSGetDefaultThreadStack(i, stackSize);
			coreinit::OSCreateThreadType(coreDefaultThread, MPTR_NULL, 0, nullptr, (uint8*)stackBase + stackSize, stackSize, 16, 1 << i, OSThread_t::THREAD_TYPE::TYPE_APP);
			coreinit::OSSetThreadName(coreDefaultThread, _defaultThreadName[i].data());
		}
	}

	void MapThreadExports()
	{
		cafeExportRegister("coreinit", OSCreateThreadType, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSCreateThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", __OSCreateThreadType, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSExitThread, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSGetCurrentThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadSpecific, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSGetThreadSpecific, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadName, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSGetThreadName, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSRunThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSDetachThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSJoinThread, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSResumeThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSContinueThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSuspendThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", __OSSuspendThreadNolock, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSleepThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSWakeupThread, LogType::CoreinitThread);

		cafeExportRegisterFunc(EmuCoreD_GuestYield, "coreinit", "OSYieldThread", LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSleepTicks, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSSetThreadDeallocator, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadCleanupCallback, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadPriority, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSGetThreadPriority, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSSetThreadAffinity, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSGetThreadAffinity, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSIsThreadTerminated, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSIsThreadSuspended, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSCancelThread, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSTestThreadCancel, LogType::CoreinitThread);

		cafeExportRegister("coreinit", OSGetDefaultThread, LogType::CoreinitThread);

		// OSThreadQueue
		cafeExportRegister("coreinit", OSInitThreadQueue, LogType::CoreinitThread);
		cafeExportRegister("coreinit", OSInitThreadQueueEx, LogType::CoreinitThread);
    }

	void InitializeThread()
	{
		OSInitThreadQueue(g_activeThreadQueue.GetPtr());
		for (sint32 i = 0; i < Espresso::CORE_COUNT; i++)
		{
			g_coreRunQueueThreadCount[i].reset();
			OSInitThreadQueue(g_coreRunQueue.GetPtr() + i);
		}
		for (sint32 i = 0; i < Espresso::CORE_COUNT; i++)
			__currentCoreThread[i] = nullptr;
		__OSInitDefaultThreads();
		__OSInitTerminatorThreads();
	}
}
