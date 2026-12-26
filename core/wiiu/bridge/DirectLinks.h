// SPDX-License-Identifier: GPL-3.0-or-later
// A translated function reaches another one through the jump table: work out the slot, read it, jump to what it holds.
// Most calls name their target, so once that is translated the call jumps straight to it. A call starts out as a branch
// to its own way through the table (the stub) and goes back to it when the target is thrown away.
//
// B and BL may be replaced while other threads run them (Arm ARM, concurrent modification and execution), so nobody has
// to stop: a thread takes either the old way or the new one, and both are right. Translated code is never freed.
#pragma once
#include "Common/precompiled.h"

#include <atomic>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace EmuCoreDLinks
{
	struct Site
	{
		uint32 target;     // address in the game
		uint32 siteOffset; // of the branch, in bytes from the start of the function
		uint32 stubOffset;
	};

	namespace detail
	{
		struct Placed
		{
			uint32* site;
			const uint32* stub;

			bool operator==(const Placed&) const = default;
		};

		// all of it is guarded by the lock of the recompiler, but for s_fresh: every thread that translates has its own
		inline std::unordered_map<uint32, std::vector<Placed>> s_byTarget;
		inline std::unordered_map<const void*, std::vector<Site>> s_byFunction;
		inline thread_local std::unordered_map<const void*, std::vector<Site>> s_fresh;

		inline void Point(uint32* site, const void* to)
		{
			const ptrdiff_t distance = ((const uint8*)to - (const uint8*)site) / 4;
			if (distance < -(1 << 25) || distance >= (1 << 25))
				return; // out of reach of a branch: the table does it
			const uint32 word = (std::atomic_ref<uint32>(*site).load(std::memory_order_relaxed) & 0xFC000000u) | ((uint32)distance & 0x03FFFFFFu);
			std::atomic_ref<uint32>(*site).store(word, std::memory_order_release);
			__builtin___clear_cache((char*)site, (char*)(site + 1));
		}
	}

	// The calls of a function that has just been translated to <code>. Nothing is linked yet.
	inline void Translated(const void* code, std::vector<Site>&& sites)
	{
		detail::s_fresh.clear(); // of a function that was given up
		if (!sites.empty())
			detail::s_fresh.emplace(code, std::move(sites));
	}

	// <code> is in use from now on. <entryOf> gives the translated code of an address, null if there is none.
	template<typename EntryOf>
	void Activate(const void* code, EntryOf&& entryOf)
	{
		auto fresh = detail::s_fresh.find(code);
		if (fresh == detail::s_fresh.end())
			return;
		for (const Site& site : fresh->second)
		{
			const detail::Placed placed{(uint32*)((uint8*)code + site.siteOffset), (const uint32*)((const uint8*)code + site.stubOffset)};
			detail::s_byTarget[site.target].push_back(placed);
			if (const void* entry = entryOf(site.target))
				detail::Point(placed.site, entry);
		}
		detail::s_byFunction[code] = std::move(fresh->second);
		detail::s_fresh.erase(fresh);
	}

	// <target> is translated now, or again.
	inline void EntrySet(uint32 target, const void* entry)
	{
		if (auto it = detail::s_byTarget.find(target); it != detail::s_byTarget.end())
			for (const detail::Placed& placed : it->second)
				detail::Point(placed.site, entry);
	}

	// <target> is no longer translated.
	inline void EntryRemoved(uint32 target)
	{
		if (auto it = detail::s_byTarget.find(target); it != detail::s_byTarget.end())
			for (const detail::Placed& placed : it->second)
				detail::Point(placed.site, placed.stub);
	}

	// <code> is thrown away. A thread may still be inside: its calls go through the table again.
	inline void Removed(const void* code)
	{
		auto function = detail::s_byFunction.find(code);
		if (function == detail::s_byFunction.end())
			return;
		for (const Site& site : function->second)
		{
			const detail::Placed placed{(uint32*)((uint8*)code + site.siteOffset), (const uint32*)((const uint8*)code + site.stubOffset)};
			detail::Point(placed.site, placed.stub);
			if (auto it = detail::s_byTarget.find(site.target); it != detail::s_byTarget.end())
			{
				std::erase(it->second, placed);
				if (it->second.empty())
					detail::s_byTarget.erase(it);
			}
		}
		detail::s_byFunction.erase(function);
	}

	inline void Clear()
	{
		detail::s_byTarget.clear();
		detail::s_byFunction.clear();
		detail::s_fresh.clear();
	}
}
