// SPDX-License-Identifier: GPL-3.0-or-later
// Stops the game's threads where each of them can be brought back later, for quick saves. All but the first need the
// scheduler lock. The functions are in coreinit_Thread.cpp and coreinit_Synchronization.cpp.
//
// A thread that used up its time slice is described by its registers in the game's memory. One that waits inside a
// system function is taken out of its queue when the save is loaded, and calls the function again. A thread that was
// just woken there has to go on until the function returns, because what it was woken with is known only to the host.
#pragma once

#include <string>

class StateStream;

namespace coreinit
{
	void EmuCoreD_HoldGuestThreads(bool hold);
	bool EmuCoreD_GuestThreadsAtRest(std::string* whoIsNot);
	bool EmuCoreD_NoGuestThreadRuns();
	void EmuCoreD_GuestThreadsState(StateStream& stream);
	void EmuCoreD_KeepCondLockCount(int lockCount);
	void OSAlarm_State(StateStream& stream);
}
