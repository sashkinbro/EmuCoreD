// SPDX-License-Identifier: GPL-3.0-or-later
// Quick saves. The work is done on the GPU thread: the pictures belong to it, and while it is here it can neither signal
// the game nor wait for the scheduler that this holds.
#include "bridge/QuickSave.h"
#include "bridge/GpuState.h"
#include "bridge/GuestThreads.h"
#include "bridge/SavedValues.h"
#include "bridge/StateFile.h"

#include "Cafe/CafeSystem.h"
#include "Cafe/HW/Espresso/PPCState.h"
#include "Cafe/HW/Espresso/Recompiler/PPCRecompiler.h"
#include "Cafe/HW/MMU/MMU.h"
#include "Cafe/IOSU/fsa/iosu_fsa.h"
#include "Cafe/IOSU/kernel/iosu_kernel.h"
#include "Cafe/OS/RPL/rpl.h"
#include "Cafe/OS/libs/TCL/TCL.h"
#include "Cafe/OS/libs/coreinit/coreinit_Thread.h"
#include "Cafe/OS/libs/nlibcurl/nlibcurl.h"
#include "Common/CafeStaticVar.h"

void PPCTimer_State(StateStream& stream);
void EmuCoreD_FreezeGuestClock(bool frozen);
void coreinit_sysAreaState(StateStream& stream);

std::atomic_bool g_emucoredQuickSaveWaits = false;

namespace
{
	constexpr uint32 kVersion = 1;
	constexpr uint32 kBlock = 64 * 1024;

	struct Request
	{
		std::string path;
		bool load;
		std::string result, whoIsNot;
	};
	std::mutex s_mutex;
	std::condition_variable s_done;
	Request* s_request = nullptr; // guarded by s_mutex, as is what it points to

	bool IsZero(const uint8* block, uint32 size)
	{
		const uint64* words = (const uint64*)block;
		uint64 any = 0;
		for (uint32 i = 0; i < size / 8; i += 8)
		{
			for (uint32 j = 0; j < 8; j++)
				any |= words[i + j];
			if (any)
				return false;
		}
		return true;
	}

	void MemoryState(StateStream& stream)
	{
		stream.Section("memory");
		std::vector<uint8> held; // one byte per block
		std::vector<uint8> code(kBlock);
		for (MMURange* range : memory_getMMURanges())
		{
			if (range == &mmuRange_IOSU_AREA)
				continue; // belongs to the services of the system, which go on as they are
			uint32 base = range->getBase(), size = range->getSize();
			uint8 mapped = range->isMapped() ? 1 : 0;
			stream.Value(base);
			stream.Value(size);
			stream.Value(mapped);
			if (base != range->getBase() || size != range->getSize() || mapped != (range->isMapped() ? 1 : 0))
				return stream.Fail("the memory is laid out differently");
			if (!mapped)
				continue;
			uint8* memory = range->getPtr();
			const uint32 blocks = (size + kBlock - 1) / kBlock;
			auto sizeOf = [&](uint32 block) { return std::min(kBlock, size - block * kBlock); };
			held.assign(blocks, 0);
			if (!stream.Loading())
				for (uint32 block = 0; block < blocks; block++)
					held[block] = !IsZero(memory + (size_t)block * kBlock, sizeOf(block));
			stream.Bytes(held.data(), held.size());
			const bool isCode = base < PPC_REC_CODE_AREA_SIZE;
			for (uint32 block = 0; block < blocks && stream.Ok(); block++)
			{
				uint8* data = memory + (size_t)block * kBlock;
				const uint32 bytes = sizeOf(block);
				if (!stream.Loading())
				{
					if (held[block])
						stream.Bytes(data, bytes);
					continue;
				}
				if (isCode)
				{
					// what was compiled from it stays valid as long as the code is the same
					if (held[block])
						stream.Bytes(code.data(), bytes);
					else
						std::memset(code.data(), 0, bytes);
					if (std::memcmp(data, code.data(), bytes) == 0)
						continue;
					std::memcpy(data, code.data(), bytes);
					PPCRecompiler_invalidateRange(base + block * kBlock, base + block * kBlock + bytes);
				}
				else if (held[block])
					stream.Bytes(data, bytes);
				else if (!IsZero(data, bytes))
					std::memset(data, 0, bytes);
			}
		}
	}

	// What can be refused before anything of the running game is touched
	void Introduction(StateStream& stream, std::string& error)
	{
		uint32 version = kVersion;
		uint64 title = CafeSystem::GetForegroundTitleId();
		stream.Value(version);
		stream.Value(title);
		if (!stream.Ok())
			error = "damaged";
		else if (version != kVersion)
			error = "other_version";
		else if (title != CafeSystem::GetForegroundTitleId())
			error = "other_game";
		if (!error.empty())
			return;
		const bool allThere = CafeStaticData::State(stream);
		if (!stream.Ok())
		{
			error = allThere ? "other_version" : "not_ready"; // a game that has just been started is still loading its modules
			return;
		}
		RPLLoader_CheckModules(stream);
		if (!stream.Ok())
			error = "not_ready";
	}

	void Everything(StateStream& stream)
	{
		MemoryState(stream);
		coreinit_sysAreaState(stream);
		RPLLoader_State(stream);
		PPCTimer_State(stream);
		coreinit::OSAlarm_State(stream);
		SavedValue::State(stream);
		iosu::kernel::State(stream);
		iosu::fsa::State(stream);
		coreinit::EmuCoreD_GuestThreadsState(stream);
		EmuCoreD_GpuState(stream);
		stream.Section("end");
	}

	std::string Run(const std::string& path, bool load)
	{
		StateFile file(path, load);
		if (!file.Ok())
			return load ? "damaged" : "storage";
		StateStream stream(file, load);
		std::string error;
		Introduction(stream, error);
		if (!error.empty())
		{
			ecdLog_log(LogType::Force, "Quick save refused: {} ({})", error, stream.Error());
			return error;
		}
		Everything(stream);
		if (!stream.Ok())
		{
			ecdLog_log(LogType::Force, "Quick save: {}", stream.Error());
			return load ? "failed" : "storage";
		}
		return load || file.Finish() ? "" : "storage";
	}
} // namespace

void EmuCoreD_QuickSaveStep()
{
	std::unique_lock lock(s_mutex);
	if (!s_request || !g_emucoredQuickSaveWaits)
		return;
	std::string who;
	if (!TCL::EmuCoreD_GpuIsIdle())
	{
		s_request->whoIsNot = "the GPU";
		return;
	}
	__OSLockScheduler();
	bool ready = coreinit::EmuCoreD_NoGuestThreadRuns();
	if (!ready)
		who = "a core";
	// also before a load: an answer or file data on its way would end up in the restored game
	ready = ready && iosu::kernel::AtRest(&who) && nlibcurl::EmuCoreD_AtRest(s_request->load, &who);
	if (ready && !s_request->load)
		ready = TCL::EmuCoreD_GpuIsIdle() && coreinit::EmuCoreD_GuestThreadsAtRest(&who) && EmuCoreD_GpuCanBeSaved(&who);
	if (!ready)
	{
		__OSUnlockScheduler();
		s_request->whoIsNot = who;
		return;
	}
	const auto start = std::chrono::steady_clock::now();
	EmuCoreD_FreezeGuestClock(true); // the time this takes does not exist for the game
	s_request->result = Run(s_request->path, s_request->load);
	EmuCoreD_FreezeGuestClock(false);
	__OSUnlockScheduler();
	ecdLog_log(LogType::Force, "Quick {}: {} after {} ms", s_request->load ? "load" : "save", s_request->result.empty() ? "done" : s_request->result,
		std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
	g_emucoredQuickSaveWaits = false;
	s_request = nullptr;
	s_done.notify_all();
}

std::string EmuCoreD_QuickSave(const std::string& path, bool load)
{
	Request request{path, load, "busy", {}};
	// the game is held for a moment; if a thread is at a place that can't be saved, it goes on a little and is held again
	for (int attempt = 0; attempt < 40; attempt++)
	{
		coreinit::EmuCoreD_HoldGuestThreads(true);
		{
			std::unique_lock lock(s_mutex);
			s_request = &request;
			g_emucoredQuickSaveWaits = true;
			TCL::TCLGPUWake();
			s_done.wait_for(lock, std::chrono::milliseconds(100), [] { return s_request == nullptr; });
			// a save that has begun holds the mutex, so here it is either over or has not begun
			const bool over = s_request == nullptr;
			s_request = nullptr;
			g_emucoredQuickSaveWaits = false;
			if (over)
				return request.result; // still held: the caller decides whether the game goes on
		}
		coreinit::EmuCoreD_HoldGuestThreads(false);
		std::this_thread::sleep_for(std::chrono::milliseconds(20 + attempt % 5 * 7));
	}
	ecdLog_log(LogType::Force, "Quick {}: the game can't be held, last: {}", load ? "load" : "save", request.whoIsNot);
	coreinit::EmuCoreD_HoldGuestThreads(true);
	return "busy";
}
