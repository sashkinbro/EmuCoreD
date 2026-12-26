// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 EmuCore Team
#include "PPCRecompilerMemory.h"
#include "bridge/ThreadData.h"

#include <cstdlib>
#include <mutex>
#include <new>
#include <sys/mman.h>

namespace
{
	constexpr size_t GRANULE = 16;
	constexpr size_t LARGEST = 2048;
	constexpr size_t CLASSES = LARGEST / GRANULE + 1; // by size, the first one stays empty
	constexpr size_t CHUNK_SIZE = 64 * 1024;		  // holds blocks of one class
	constexpr size_t REGION_SIZE = 256 * 1024 * 1024;

	struct Block
	{
		Block* next;
	};

	struct Lists
	{
		Block* free[CLASSES]{};
	};

	std::mutex s_mutex; // for the next two
	Lists s_shared;		// freed by threads that do not translate, and left by those which have ended
	size_t s_chunkCount;
	uint8_t s_classOfChunk[REGION_SIZE / CHUNK_SIZE];

	uint8_t* const s_region = [] {
		void* p = mmap(nullptr, REGION_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		return p == MAP_FAILED ? nullptr : (uint8_t*)p;
	}();

	void* Refill(Lists& lists, size_t sizeClass)
	{
		std::lock_guard lock(s_mutex);
		Block* list = s_shared.free[sizeClass];
		s_shared.free[sizeClass] = nullptr;
		if (!list)
		{
			if (!s_region || s_chunkCount == REGION_SIZE / CHUNK_SIZE)
				return nullptr;
			uint8_t* const chunk = s_region + s_chunkCount * CHUNK_SIZE;
			s_classOfChunk[s_chunkCount++] = (uint8_t)sizeClass;
			const size_t size = sizeClass * GRANULE;
			for (size_t offset = CHUNK_SIZE / size * size; offset != 0;)
			{
				offset -= size;
				Block* block = (Block*)(chunk + offset);
				block->next = list;
				list = block;
			}
		}
		lists.free[sizeClass] = list->next;
		return list;
	}

	void Free(void* p, size_t offset)
	{
		const size_t sizeClass = s_classOfChunk[offset / CHUNK_SIZE];
		Block* block = (Block*)p;
		if (Lists* lists = (Lists*)EmuCoreD_Thread().recompilerLists)
		{
			block->next = lists->free[sizeClass];
			lists->free[sizeClass] = block;
			return;
		}
		std::lock_guard lock(s_mutex);
		block->next = s_shared.free[sizeClass];
		s_shared.free[sizeClass] = block;
	}

	// what is left of a thread's lists when it ends
	struct OwnLists : Lists
	{
		~OwnLists()
		{
			std::lock_guard lock(s_mutex);
			for (size_t sizeClass = 0; sizeClass < CLASSES; sizeClass++)
			{
				while (Block* block = free[sizeClass])
				{
					free[sizeClass] = block->next;
					block->next = s_shared.free[sizeClass];
					s_shared.free[sizeClass] = block;
				}
			}
		}
	};
	static_assert(CLASSES <= 256);
}

PPCRecompilerMemory::Scope::Scope()
{
	static thread_local OwnLists s_lists;
	EmuCoreDThreadData& thread = EmuCoreD_Thread();
	m_previous = thread.recompilerLists;
	thread.recompilerLists = &s_lists;
}

PPCRecompilerMemory::Scope::~Scope()
{
	EmuCoreD_Thread().recompilerLists = m_previous;
}

void* operator new(size_t size)
{
	if (size <= LARGEST)
	{
		if (Lists* lists = (Lists*)EmuCoreD_Thread().recompilerLists)
		{
			const size_t sizeClass = size == 0 ? 1 : (size + GRANULE - 1) / GRANULE;
			if (Block* block = lists->free[sizeClass])
			{
				lists->free[sizeClass] = block->next;
				return block;
			}
			if (void* block = Refill(*lists, sizeClass))
				return block;
		}
	}
	while (true)
	{
		if (void* p = std::malloc(size == 0 ? 1 : size)) [[likely]]
			return p;
		const std::new_handler handler = std::get_new_handler();
		if (!handler)
			throw std::bad_alloc();
		handler();
	}
}

void operator delete(void* p) noexcept
{
	if (const size_t offset = (size_t)p - (size_t)s_region; offset < REGION_SIZE && s_region) [[unlikely]]
		Free(p, offset);
	else
		std::free(p);
}

void operator delete(void* p, size_t) noexcept
{
	operator delete(p);
}
