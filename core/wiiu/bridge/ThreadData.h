// SPDX-License-Identifier: GPL-3.0-or-later
// What the core keeps per host thread. Its thread_local variables are read on every call of a system function, and for
// Android 8 and 9 the compiler can only build them as slow library calls: they took a fifth of the main thread's work in
// New Super Mario Bros. U. Since Android 10 the system leaves one slot of its own thread block to the app; a variable
// there costs two loads. Older systems use an ordinary thread key.
#pragma once

#include <android/api-level.h>
#include <new>
#include <pthread.h>
#include <stdlib.h>

struct EmuCoreDThreadData
{
	struct PPCInterpreter_t* interpreter = nullptr;
	class Fiber* fiber = nullptr;
	class Fiber* schedulerFiber = nullptr;
	int schedulerLocks = 0;
	unsigned int coreIndex = 0;
	void* recompilerLists = nullptr; // PPCRecompilerMemory, while the thread translates
};

constexpr int EMUCORED_TLS_SLOT_APP = 2; // TLS_SLOT_APP in bionic's asm_tls.h

inline void** EmuCoreD_ThreadBlock()
{
	void** block;
	// volatile: code that resumes on another thread must read it again
	__asm__ volatile("mrs %0, tpidr_el0" : "=r"(block));
	return block;
}

inline const bool g_emucoredAppSlot = android_get_device_api_level() >= 29 && EmuCoreD_ThreadBlock()[EMUCORED_TLS_SLOT_APP] == nullptr;

__attribute__((noinline)) inline EmuCoreDThreadData* EmuCoreD_FindThreadData()
{
	static const pthread_key_t s_key = [] {
		pthread_key_t key;
		if (pthread_key_create(&key, [](void* data) {
				if (g_emucoredAppSlot)
					EmuCoreD_ThreadBlock()[EMUCORED_TLS_SLOT_APP] = nullptr;
				free(data);
			}) != 0)
			__builtin_trap();
		return key;
	}();
	auto* data = static_cast<EmuCoreDThreadData*>(pthread_getspecific(s_key));
	if (!data)
	{
		// not with operator new, which asks for this data itself
		data = new (malloc(sizeof(EmuCoreDThreadData))) EmuCoreDThreadData();
		pthread_setspecific(s_key, data);
	}
	if (g_emucoredAppSlot)
		EmuCoreD_ThreadBlock()[EMUCORED_TLS_SLOT_APP] = data;
	return data;
}

// Not for code that a fiber can leave and resume on another thread between the call and the use of the result.
inline EmuCoreDThreadData& EmuCoreD_Thread()
{
	if (g_emucoredAppSlot) [[likely]]
		if (void* data = EmuCoreD_ThreadBlock()[EMUCORED_TLS_SLOT_APP]) [[likely]]
			return *static_cast<EmuCoreDThreadData*>(data);
	return *EmuCoreD_FindThreadData();
}
