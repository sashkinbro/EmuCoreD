#include "Common/precompiled.h"
namespace coreinit { uint64 EmuCoreD_ShortestWaitNs(); }
#include "Cafe/OS/common/OSCommon.h"
#include "Cafe/OS/libs/coreinit/coreinit.h"
#include "Cafe/OS/libs/coreinit/coreinit_Thread.h"
#include "Cafe/OS/libs/coreinit/coreinit_Alarm.h"
#include "Cafe/OS/libs/coreinit/coreinit_Time.h"
#include "util/helpers/fspinlock.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "bridge/GuestThreads.h"

namespace coreinit
{
	/************* OSEvent ************/

	void OSInitEvent(OSEvent* event, OSEvent::EVENT_STATE initialState, OSEvent::EVENT_MODE mode)
	{
		event->magic = 'eVnT';
		ecd_assert_debug(event->magic == 0x65566e54);
		event->userData = nullptr;
		event->ukn08 = 0;
		event->state = initialState;
		event->mode = mode;
		OSInitThreadQueueEx(&event->threadQueue, event);
	}

	void OSInitEventEx(OSEvent* event, OSEvent::EVENT_STATE initialState, OSEvent::EVENT_MODE mode, void* userData)
	{
		OSInitEvent(event, initialState, mode);
		event->userData = userData;
	}

	void OSResetEvent(OSEvent* event)
	{
		__OSLockScheduler();
		if (event->state == OSEvent::EVENT_STATE::STATE_SIGNALED)
			event->state = OSEvent::EVENT_STATE::STATE_NOT_SIGNALED;
		__OSUnlockScheduler();
	}

	void OSWaitEventInternal(OSEvent* event)
	{
		if (event->state == OSEvent::EVENT_STATE::STATE_SIGNALED)
		{
			if (event->mode == OSEvent::EVENT_MODE::MODE_AUTO)
				event->state = OSEvent::EVENT_STATE::STATE_NOT_SIGNALED;
		}
		else
		{
			// enter wait queue
			event->threadQueue.queueAndWait(OSGetCurrentThread());
		}
	}

	void OSWaitEvent(OSEvent* event)
	{
		__OSLockScheduler();
		OSWaitEventInternal(event);
		__OSUnlockScheduler();
	}

	struct WaitEventWithTimeoutData
	{
		OSThread_t* thread;
		OSThreadQueue* threadQueue;
		std::atomic_bool hasTimeout;
	};

	void _OSWaitEventWithTimeoutHandler(uint64 currentTick, void* context)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		WaitEventWithTimeoutData* data = (WaitEventWithTimeoutData*)context;
		if (data->thread->state == OSThread_t::THREAD_STATE::STATE_WAITING)
		{
			data->hasTimeout = true;
			data->threadQueue->cancelWait(data->thread);
		}
	}

	bool OSWaitEventWithTimeout(OSEvent* event, uint64 timeout)
	{
		__OSLockScheduler();
		if (event->state == OSEvent::EVENT_STATE::STATE_SIGNALED)
		{
			if (event->mode == OSEvent::EVENT_MODE::MODE_AUTO)
				event->state = OSEvent::EVENT_STATE::STATE_NOT_SIGNALED;
		}
		else
		{
			if (timeout == 0)
			{
				// fail immediately
				__OSUnlockScheduler();
				return false;
			}
			// wait and set timeout

			// workaround for a bad implementation in some Unity games (like Qube Directors Cut, see FEventWiiU::Wait)
			// where the the return value of OSWaitEventWithTimeout is ignored and instead the game measures the elapsed time to determine if a timeout occurred
			if (timeout < 0x00FFFFFFFFFFFFFFULL)
				timeout = timeout * 98ULL / 100ULL; // 98% (we want the function to return slightly before the actual timeout)

			timeout = std::max<uint64>(timeout, EmuCoreD_ShortestWaitNs());

			WaitEventWithTimeoutData data;
			data.thread = OSGetCurrentThread();
			data.threadQueue = &event->threadQueue;
			data.hasTimeout = false;
			auto hostAlarm = coreinit::OSHostAlarmCreate(OSGetTime() + coreinit::EspressoTime::ConvertNsToTimerTicks(timeout), 0, _OSWaitEventWithTimeoutHandler, &data);
			event->threadQueue.queueAndWait(OSGetCurrentThread());
			coreinit::OSHostAlarmDestroy(hostAlarm);
			if (data.hasTimeout)
			{
				__OSUnlockScheduler();
				return false;
			}
		}
		__OSUnlockScheduler();
		return true;
	}

	void OSSignalEventInternal(OSEvent* event)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		if (event->state == OSEvent::EVENT_STATE::STATE_SIGNALED)
		{
			return;
		}
		if (event->mode == OSEvent::EVENT_MODE::MODE_AUTO)
		{
			// in auto mode wake up one thread or if there is none then set signaled
			if (event->threadQueue.isEmpty())
				event->state = OSEvent::EVENT_STATE::STATE_SIGNALED;
			else
				event->threadQueue.wakeupSingleThreadWaitQueue(true);
		}
		else
		{
			// in manual mode wake up all threads and set to signaled
			event->state = OSEvent::EVENT_STATE::STATE_SIGNALED;
			event->threadQueue.wakeupEntireWaitQueue(true);
		}
	}

	void OSSignalEvent(OSEvent* event)
	{
		__OSLockScheduler();
		OSSignalEventInternal(event);
		__OSUnlockScheduler();
	}

	void OSSignalEventAllInternal(OSEvent* event)
	{
		if (event->state == OSEvent::EVENT_STATE::STATE_SIGNALED)
		{
			return;
		}
		if (event->mode == OSEvent::EVENT_MODE::MODE_AUTO)
		{
			// in auto mode wake up one thread or if there is none then set signaled
			if (event->threadQueue.isEmpty())
				event->state = OSEvent::EVENT_STATE::STATE_SIGNALED;
			else
				event->threadQueue.wakeupEntireWaitQueue(true);
		}
		else
		{
			// in manual mode wake up all threads and set to signaled
			event->state = OSEvent::EVENT_STATE::STATE_SIGNALED;
			event->threadQueue.wakeupEntireWaitQueue(true);
		}
	}

	void OSSignalEventAll(OSEvent* event)
	{
		__OSLockScheduler();
		OSSignalEventAllInternal(event);
		__OSUnlockScheduler();
	}

	/************* OSRendezvous ************/

	CafeStaticVar<OSEvent> g_rendezvousEvent{coreinit::g_coreinitStaticData};

	void OSInitRendezvous(OSRendezvous* rendezvous)
	{
		__OSLockScheduler();
		rendezvous->userData = rendezvous;
		for (sint32 i = 0; i < PPC_CORE_COUNT; i++)
			rendezvous->coreHit[i] = 0;
		__OSUnlockScheduler();
	}

	bool OSWaitRendezvous(OSRendezvous* rendezvous, uint32 coreMask)
	{
		__OSLockScheduler();
		rendezvous->coreHit[OSGetCoreId()] = 1;
		OSSignalEventAllInternal(g_rendezvousEvent.GetPtr());
		while (true)
		{
			bool metAll = true;
			for(sint32 i=0; i<PPC_CORE_COUNT; i++)
			{ 
				if( (coreMask & (1<<i)) == 0 )
					continue; // core not required by core mask
				if (rendezvous->coreHit[i] == 0)
				{
					metAll = false;
					break;
				}
			}
			if (metAll)
				break;
			OSWaitEventInternal(g_rendezvousEvent.GetPtr());
		}
		__OSUnlockScheduler();
		return true;
	}

	/************* OSMutex ************/

	void OSInitMutexEx(OSMutex* mutex, void* userData)
	{
		mutex->magic = 'mUtX';
		mutex->userData = userData;
		mutex->ukn08 = 0;
		mutex->owner = nullptr;
		mutex->lockCount = 0;
		OSInitThreadQueueEx(&mutex->threadQueue, mutex);
	}

	void OSInitMutex(OSMutex* mutex)
	{
		OSInitMutexEx(mutex, nullptr);
	}

	// Nobody else wants most mutexes at that moment (Assassin's Creed III takes and returns 450000 per second), so they are
	// taken and returned without the scheduler lock:
	// - the owner field goes from null to a thread by compare-and-swap only, whether the scheduler lock is held or not
	// - lockCount and the list of mutexes of a thread are changed by the owner only
	// - a thread that has to wait first counts itself here and then looks at the owner once more; the owner first clears
	//   the field and then looks at the count. So one of them always sees the other, and no wake-up is lost. The waiting
	//   thread holds the scheduler lock from the count until it is in the queue of the mutex.
	// Several mutexes can share a count. That only costs the shortcut.
	static std::atomic<uint32> s_mutexWaiters[1024];

	static std::atomic<uint32>& MutexWaiters(OSMutex* mutex)
	{
		const uint32 address = memory_getVirtualOffsetFromPointer(mutex);
		return s_mutexWaiters[(address >> 2 ^ address >> 12) % std::size(s_mutexWaiters)];
	}

	static std::atomic<uint32be>& MutexOwner(OSMutex* mutex)
	{
		static_assert(sizeof(mutex->owner) == sizeof(std::atomic<uint32be>));
		return *reinterpret_cast<std::atomic<uint32be>*>(&mutex->owner);
	}

	// atomic operations need an aligned address. Mutexes elsewhere (nn_act has one) always take the scheduler lock
	static bool IsAligned(const OSMutex* mutex)
	{
		return ((uintptr_t)&mutex->owner & 3) == 0;
	}

	static bool MutexIsFree(OSMutex* mutex)
	{
		return IsAligned(mutex) ? MutexOwner(mutex).load() == uint32be(0) : mutex->owner == nullptr;
	}

	static bool TakeFreeMutex(OSMutex* mutex, OSThread_t* thread)
	{
		if (IsAligned(mutex))
			return mutex->owner.atomic_compare_exchange(nullptr, thread);
		if (mutex->owner != nullptr)
			return false;
		mutex->owner = thread;
		return true;
	}

	// The next owner may already be at it when the scheduler lock is still held here: it must not get the mutex before the
	// lock count and the list are done, or a late zero wipes out its own count and the mutex can never be returned.
	static void SetMutexFree(OSMutex* mutex)
	{
		if (IsAligned(mutex))
			MutexOwner(mutex).store(uint32be(0));
		else
			mutex->owner = nullptr;
	}

	void EmuCoreD_ForgetMutexWaiters()
	{
		for (auto& count : s_mutexWaiters)
			count.store(0);
	}

	static bool MutexShortcuts()
	{
		static const bool s_on = PerfLog::Tunable("quick_mutex", 1) != 0;
		return s_on;
	}

	static bool QuickLockMutex(OSMutex* mutex, OSThread_t* thread)
	{
		if (!MutexShortcuts() || !IsAligned(mutex) || thread->requestFlags != OSThread_t::REQUEST_FLAG_NONE)
			return false;
		if (mutex->owner == thread)
		{
			mutex->lockCount = mutex->lockCount + 1;
			return true;
		}
		if (!mutex->owner.atomic_compare_exchange(nullptr, thread))
			return false;
		mutex->lockCount = 1;
		thread->mutexQueue.addMutex(mutex);
		return true;
	}

	static bool QuickUnlockMutex(OSMutex* mutex, OSThread_t* thread)
	{
		if (!MutexShortcuts() || !IsAligned(mutex) || mutex->owner != thread)
			return false;
		const sint32 count = mutex->lockCount;
		if (count > 1)
		{
			mutex->lockCount = count - 1;
			return true;
		}
		std::atomic<uint32>& waiters = MutexWaiters(mutex);
		// a waiting thread may have lent its priority
		if (count != 1 || waiters.load() != 0 || thread->context.boostCount != 0 || thread->effectivePriority != thread->basePriority)
			return false;
		mutex->lockCount = 0;
		thread->mutexQueue.removeMutex(mutex);
		MutexOwner(mutex).store(uint32be(0));
		if (waiters.load() != 0) [[unlikely]]
		{
			__OSLockScheduler();
			__OSUpdateThreadEffectivePriority(thread);
			if (mutex->magic == (uint32)'mUtX' && !mutex->threadQueue.isEmpty())
				mutex->threadQueue.wakeupSingleThreadWaitQueue(true, true);
			__OSUnlockScheduler();
		}
		return true;
	}

	void OSLockMutexInternal(OSMutex* mutex)
	{
		OSThread_t* currentThread = OSGetCurrentThread();
		int_fast32_t failedAttempts = 0;
		while (true)
		{
			if (TakeFreeMutex(mutex, currentThread))
			{
				ecd_assert_debug(mutex->lockCount == 0);
				mutex->lockCount = 1;
				// ecd_assert_debug(mutex->next == nullptr && mutex->prev == nullptr); -> not zero initialized
				currentThread->mutexQueue.addMutex(mutex);
				break;
			}
			else if (mutex->owner == currentThread)
			{
				mutex->lockCount = mutex->lockCount + 1;
				break;
			}
			else
			{
				if (failedAttempts >= 0x800)
					ecdLog_log(LogType::Force, "Detected long-term contested OSLockMutex");
				std::atomic<uint32>& waiters = MutexWaiters(mutex);
				waiters.fetch_add(1);
				if (MutexIsFree(mutex))
				{
					waiters.fetch_sub(1);
					continue;
				}
				currentThread->waitingForMutex = mutex;
				__OSMutexLendPriority(mutex, currentThread);
				mutex->threadQueue.queueAndWait(currentThread);
				currentThread->waitingForMutex = nullptr;
				waiters.fetch_sub(1);
				failedAttempts++;
			}
		}
	}

	void OSLockMutex(OSMutex* mutex)
	{
		if (QuickLockMutex(mutex, OSGetCurrentThread()))
			return;
		__OSLockScheduler();
		OSTestThreadCancelInternal();
		OSLockMutexInternal(mutex);
		__OSUnlockScheduler();
	}

	bool OSTryLockMutex(OSMutex* mutex)
	{
		OSThread_t* currentThread = OSGetCurrentThread();
		if (QuickLockMutex(mutex, currentThread))
			return true;
		__OSLockScheduler();
		OSTestThreadCancelInternal();
		if (TakeFreeMutex(mutex, currentThread))
		{
			ecd_assert_debug(mutex->lockCount == 0);
			mutex->lockCount = 1;
			// ecd_assert_debug(mutex->next == nullptr && mutex->prev == nullptr); -> not zero initialized
			currentThread->mutexQueue.addMutex(mutex);
			// currentThread->cancelState = currentThread->cancelState | 0x10000;
		}
		else if (mutex->owner == currentThread)
		{
			mutex->lockCount = mutex->lockCount + 1;
		}
		else
		{
			__OSUnlockScheduler();
			return false;
		}
		__OSUnlockScheduler();
		return true;
	}

	void OSUnlockMutexInternal(OSMutex* mutex)
	{
		OSThread_t* currentThread = OSGetCurrentThread();
		if (mutex->lockCount == 0)
		{
			ecdLog_log(LogType::APIErrors, "OSUnlockMutex called on a mutex which is not locked");
			return;
		}
		if (mutex->owner != currentThread)
		{
			ecdLog_log(LogType::APIErrors, "OSUnlockMutex called by a different thread than the one owning it (owner=0x{:08x} currentThread=0x{:08x})", mutex->owner.GetMPTR(), MEMPTR<void>(currentThread).GetMPTR());
			return;
		}
		mutex->lockCount = mutex->lockCount - 1;
		if (mutex->lockCount == 0)
		{
			currentThread->mutexQueue.removeMutex(mutex);
			SetMutexFree(mutex);
			// give back the priority the waiters of this mutex lent (before waking one, so the reschedule sees it)
			__OSUpdateThreadEffectivePriority(currentThread);
			if (!mutex->threadQueue.isEmpty())
				mutex->threadQueue.wakeupSingleThreadWaitQueue(true, true);
		}
		// currentThread->cancelState = currentThread->cancelState & ~0x10000;
	}

	void OSUnlockMutex(OSMutex* mutex)
	{
		if (QuickUnlockMutex(mutex, OSGetCurrentThread()))
			return;
		__OSLockScheduler();
		OSUnlockMutexInternal(mutex);
		__OSUnlockScheduler();
	}

	/************* OSCond ************/

	void OSInitCond(OSCond* cond)
	{
		cond->magic = 0x634e6456;
		cond->userData = nullptr;
		cond->ukn08 = 0;
		OSInitThreadQueueEx(&cond->threadQueue, cond);
	}

	void OSInitCondEx(OSCond* cond, void* userData)
	{
		OSInitCond(cond);
		cond->userData = userData;
	}

	void OSSignalCond(OSCond* cond)
	{
		OSWakeupThread(&cond->threadQueue);
	}

	void OSWaitCond(OSCond* cond, OSMutex* mutex)
	{
		// seen in Bayonetta 2
		// releases the mutex while waiting for the condition to be signaled
		__OSLockScheduler();
		OSThread_t* currentThread = OSGetCurrentThread();
		ecd_assert_debug(mutex->owner == currentThread);
		sint32 prevLockCount = mutex->lockCount;
		// unlock mutex
		mutex->lockCount = 0;
		currentThread->mutexQueue.removeMutex(mutex);
		SetMutexFree(mutex);
		__OSUpdateThreadEffectivePriority(currentThread); // the waiters of this mutex no longer lend their priority
		if (!mutex->threadQueue.isEmpty())
			mutex->threadQueue.wakeupEntireWaitQueue(false);
		// wait on condition
		EmuCoreD_KeepCondLockCount(prevLockCount);
		cond->threadQueue.queueAndWait(currentThread);
		// reacquire mutex
		OSLockMutexInternal(mutex);
		mutex->lockCount = prevLockCount;
		EmuCoreD_KeepCondLockCount(0);
		__OSUnlockScheduler();
	}

	/************* OSSemaphore ************/

	void OSInitSemaphoreEx(OSSemaphore* semaphore, sint32 initialCount, void* userData)
	{
		__OSLockScheduler();
		semaphore->magic = 0x73506852;
		semaphore->userData = userData;
		semaphore->ukn08 = 0;
		semaphore->count = initialCount;
		OSInitThreadQueueEx(&semaphore->threadQueue, semaphore);
		__OSUnlockScheduler();
	}

	void OSInitSemaphore(OSSemaphore* semaphore, sint32 initialCount)
	{
		OSInitSemaphoreEx(semaphore, initialCount, nullptr);
	}

	sint32 OSWaitSemaphoreInternal(OSSemaphore* semaphore)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		while (true)
		{
			sint32 prevCount = semaphore->count;
			if (prevCount > 0)
			{
				semaphore->count = prevCount - 1;
				return prevCount;
			}
			semaphore->threadQueue.queueAndWait(OSGetCurrentThread());
		}
	}

	sint32 OSWaitSemaphore(OSSemaphore* semaphore)
	{
		__OSLockScheduler();
		sint32 r = OSWaitSemaphoreInternal(semaphore);
		__OSUnlockScheduler();
		return r;
	}

	sint32 OSTryWaitSemaphore(OSSemaphore* semaphore)
	{
		__OSLockScheduler();
		sint32 prevCount = semaphore->count;
		if (prevCount > 0)
		{
			semaphore->count = prevCount - 1;
		}
		__OSUnlockScheduler();
		return prevCount;
	}

	sint32 OSSignalSemaphoreInternal(OSSemaphore* semaphore, bool reschedule)
	{
		ecd_assert_debug(__OSHasSchedulerLock());
		sint32 prevCount = semaphore->count;
		semaphore->count = prevCount + 1;
		semaphore->threadQueue.wakeupEntireWaitQueue(reschedule);
		return prevCount;
	}

	sint32 OSSignalSemaphore(OSSemaphore* semaphore)
	{
		__OSLockScheduler();
		sint32 r = OSSignalSemaphoreInternal(semaphore, true);
		__OSUnlockScheduler();
		return r;
	}

	sint32 OSGetSemaphoreCount(OSSemaphore* semaphore)
	{
		// seen in Assassin's Creed 4
		__OSLockScheduler();
		sint32 currentCount = semaphore->count;
		__OSUnlockScheduler();
		return currentCount;
	}

	/************* OSFastMutex ************/

	void OSFastMutex_Init(OSFastMutex* fastMutex, void* userData)
	{
		fastMutex->magic = 0x664d7458;
		fastMutex->userData = userData;
		fastMutex->owner = nullptr;
		fastMutex->lockCount = 0;
		fastMutex->contendedState = 0;
		fastMutex->threadQueueSmall.head = nullptr;
		fastMutex->threadQueueSmall.tail = nullptr;
		fastMutex->ownedLink.next = nullptr;
		fastMutex->ownedLink.prev = nullptr;
		fastMutex->contendedLink.next = nullptr;
		fastMutex->contendedLink.prev = nullptr;
	}

	FSpinlock g_fastMutexSpinlock;

	void _OSFastMutex_AcquireContention(OSFastMutex* fastMutex)
	{
		g_fastMutexSpinlock.lock();
	}

	void _OSFastMutex_ReleaseContention(OSFastMutex* fastMutex)
	{
		g_fastMutexSpinlock.unlock();
	}

	void OSFastMutex_LockInternal(OSFastMutex* fastMutex)
	{
		ecd_assert_debug(!__OSHasSchedulerLock());
		OSThread_t* currentThread = OSGetCurrentThread();
		_OSFastMutex_AcquireContention(fastMutex);
		while (true)
		{
			if (fastMutex->owner.atomic_compare_exchange(nullptr, currentThread))//(fastMutex->owner == nullptr)
			{
				// acquire lock
				ecd_assert_debug(fastMutex->owner == currentThread);
				ecd_assert_debug(fastMutex->lockCount == 0);
				fastMutex->lockCount = 1;

				// todo - add to thread owned fast mutex queue
				break;
			}
			else if (fastMutex->owner == currentThread)
			{
				fastMutex->lockCount = fastMutex->lockCount + 1;
				break;
			}
			else
			{
				currentThread->waitingForFastMutex = fastMutex;
				__OSLockScheduler();
				fastMutex->threadQueueSmall.queueOnly(currentThread);
				_OSFastMutex_ReleaseContention(fastMutex);
				PPCCore_switchToSchedulerWithLock();
				currentThread->waitingForFastMutex = nullptr;
				__OSUnlockScheduler();
				_OSFastMutex_AcquireContention(fastMutex);
				continue;
			}
		}
		_OSFastMutex_ReleaseContention(fastMutex);
	}

	void OSFastMutex_Lock(OSFastMutex* fastMutex)
	{
		OSFastMutex_LockInternal(fastMutex);
	}

	bool OSFastMutex_TryLock(OSFastMutex* fastMutex)
	{
		OSThread_t* currentThread = OSGetCurrentThread();
		_OSFastMutex_AcquireContention(fastMutex);
		if (fastMutex->owner.atomic_compare_exchange(nullptr, currentThread))
		{
			// acquire lock
			ecd_assert_debug(fastMutex->owner == currentThread);
			ecd_assert_debug(fastMutex->lockCount == 0);
			fastMutex->lockCount = 1;

			// todo - add to thread owned fast mutex queue
		}
		else if (fastMutex->owner == currentThread)
		{
			fastMutex->lockCount = fastMutex->lockCount + 1;
		}
		else
		{
			_OSFastMutex_ReleaseContention(fastMutex);
			return false;
		}
		_OSFastMutex_ReleaseContention(fastMutex);
		return true;
	}

	void OSFastMutex_UnlockInternal(OSFastMutex* fastMutex)
	{
		ecd_assert_debug(!__OSHasSchedulerLock());
		OSThread_t* currentThread = OSGetCurrentThread();
		_OSFastMutex_AcquireContention(fastMutex);
		if (fastMutex->owner != currentThread)
		{
			// seen in Paper Mario Color Splash
			//ecdLog_log(LogType::Force, "OSFastMutex_Unlock() called on mutex which is not owned by current thread");
			_OSFastMutex_ReleaseContention(fastMutex);
			return;
		}
		ecd_assert_debug(fastMutex->lockCount > 0);
		fastMutex->lockCount = fastMutex->lockCount - 1;
		if (fastMutex->lockCount == 0)
		{
			// set owner to null
			if (!fastMutex->owner.atomic_compare_exchange(currentThread, nullptr))
			{
				ecd_assert_debug(false); // should never happen
			}
			if (!fastMutex->threadQueueSmall.isEmpty())
			{
				__OSLockScheduler();
				fastMutex->threadQueueSmall.wakeupSingleThreadWaitQueue(false);
				__OSUnlockScheduler();
			}
		}
		_OSFastMutex_ReleaseContention(fastMutex);
	}

	void OSFastMutex_Unlock(OSFastMutex* fastMutex)
	{
		//__OSLockScheduler();
		OSFastMutex_UnlockInternal(fastMutex);
		//__OSUnlockScheduler();
	}

	/************* OSFastCond ************/

	void OSFastCond_Init(OSFastCond* fastCond, void* userData)
	{
		fastCond->magic = 0x664e6456;
		fastCond->userData = userData;
		fastCond->ukn08 = 0;
		OSInitThreadQueueEx(&fastCond->threadQueue, fastCond);
	}

	void OSFastCond_Wait(OSFastCond* fastCond, OSFastMutex* fastMutex)
	{
		// releases the mutex while waiting for the condition to be signaled
		__OSLockScheduler();
		ecd_assert_debug(fastMutex->owner == OSGetCurrentThread());
		sint32 prevLockCount = fastMutex->lockCount;
		// unlock mutex
		fastMutex->lockCount = 0;
		fastMutex->owner = nullptr;
		if (!fastMutex->threadQueueSmall.isEmpty())
			fastMutex->threadQueueSmall.wakeupEntireWaitQueue(false);
		// wait on condition
		EmuCoreD_KeepCondLockCount(prevLockCount);
		fastCond->threadQueue.queueAndWait(OSGetCurrentThread());
		// reacquire mutex
		__OSUnlockScheduler();
		OSFastMutex_LockInternal(fastMutex);
		fastMutex->lockCount = prevLockCount;
		EmuCoreD_KeepCondLockCount(0);
	}

	void OSFastCond_Signal(OSFastCond* fastCond)
	{
		OSWakeupThread(&fastCond->threadQueue);
	}

	/************* init ************/

	void InitializeConcurrency()
	{
		OSInitEvent(g_rendezvousEvent.GetPtr(), OSEvent::EVENT_STATE::STATE_NOT_SIGNALED, OSEvent::EVENT_MODE::MODE_AUTO);

		// OSEvent
		cafeExportRegister("coreinit", OSInitEvent, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSInitEventEx, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSResetEvent, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSWaitEvent, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSWaitEventWithTimeout, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSSignalEvent, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSSignalEventAll, LogType::CoreinitThreadSync);

		// OSRendezvous
		cafeExportRegister("coreinit", OSInitRendezvous, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSWaitRendezvous, LogType::CoreinitThreadSync);

		// OSMutex
		cafeExportRegister("coreinit", OSInitMutex, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSInitMutexEx, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSLockMutex, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSTryLockMutex, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSUnlockMutex, LogType::CoreinitThreadSync);

		// OSCond
		cafeExportRegister("coreinit", OSInitCond, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSInitCondEx, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSSignalCond, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSWaitCond, LogType::CoreinitThreadSync);

		// OSSemaphore
		cafeExportRegister("coreinit", OSInitSemaphore, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSInitSemaphoreEx, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSWaitSemaphore, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSTryWaitSemaphore, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSSignalSemaphore, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSGetSemaphoreCount, LogType::CoreinitThreadSync);

		// OSFastMutex
		cafeExportRegister("coreinit", OSFastMutex_Init, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSFastMutex_Lock, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSFastMutex_TryLock, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSFastMutex_Unlock, LogType::CoreinitThreadSync);

		// OSFastCond
		cafeExportRegister("coreinit", OSFastCond_Init, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSFastCond_Wait, LogType::CoreinitThreadSync);
		cafeExportRegister("coreinit", OSFastCond_Signal, LogType::CoreinitThreadSync);
	}

};
