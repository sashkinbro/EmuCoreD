// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <thread>

// lwarx and stwcx.: a store must fail when another core has written the word in between, even if it wrote the same value
// back. Comparing the value alone is not enough: Sonic Lost World keeps its jobs in lists without locks, and a list head
// that was taken and returned while a core looked at it left the list broken (a crash or a freeze on the way to a level).
// Every line of guest memory has a version here. It is odd while a store is being made and moves on by two with each one.
// Lines that share a version only make a store fail now and then for no reason, which games have to expect anyway.
namespace PPCReservation
{
	constexpr uint32 LINE_BITS = 5; // 32 byte, as in the Espresso
	constexpr uint32 INDEX_BITS = 8;
	constexpr uint32 ENTRY_BITS = 6; // a cache line each

	struct alignas(1 << ENTRY_BITS) Entry
	{
		std::atomic<uint32> version;
	};
	static_assert(sizeof(Entry) == 1 << ENTRY_BITS && std::atomic<uint32>::is_always_lock_free);

	inline Entry s_entries[1 << INDEX_BITS];

	bool IsEnabled(); // guest_reservations in tuning.txt

	inline std::atomic<uint32>& VersionOf(uint32 ea)
	{
		return s_entries[(ea >> LINE_BITS) & ((1 << INDEX_BITS) - 1)].version;
	}

	// before the word is read
	inline uint32 Take(uint32 ea)
	{
		return VersionOf(ea).load(std::memory_order_acquire) & ~1u;
	}

	// false: the reservation is lost. After true nobody else stores there until Release
	inline bool Hold(uint32 ea, uint32 version)
	{
		return VersionOf(ea).compare_exchange_strong(version, version + 1, std::memory_order_acq_rel);
	}

	inline void Release(uint32 ea, uint32 version)
	{
		VersionOf(ea).store(version + 2, std::memory_order_release);
	}

	// for the atomic operations of coreinit, which end the reservations of the other cores too
	class Store
	{
	public:
		explicit Store(uint32 ea) : m_ea(ea)
		{
			for (uint32 tries = 1; !Hold(ea, m_version = Take(ea)); tries++)
				if (tries % 64 == 0)
					std::this_thread::yield();
		}
		~Store() { Release(m_ea, m_version); }
		Store(const Store&) = delete;
		Store& operator=(const Store&) = delete;

	private:
		uint32 m_ea, m_version;
	};
} // namespace PPCReservation
