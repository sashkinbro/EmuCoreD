// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <new>
#include <vector>

// Memory for the small maps of the register allocator. Every segment has two of them, and with the system allocator
// malloc and free took almost half of the time in which a function is translated. Blocks are kept for the next function.
// Only the thread that recompiles uses it, like the pool of the ranges, so there is no lock.
namespace IMLRAPool
{
	constexpr size_t BLOCK_ALIGN = 16;
	constexpr size_t BLOCK_MAX = 512;
	constexpr size_t CHUNK_SIZE = 64 * 1024;

	struct FreeBlock
	{
		FreeBlock* next;
	};

	inline FreeBlock* s_free[BLOCK_MAX / BLOCK_ALIGN + 1]{};
	inline std::byte* s_chunk{};
	inline size_t s_chunkLeft{};

	inline void* Allocate(size_t size)
	{
		if (size > BLOCK_MAX)
			return ::operator new(size);
		const size_t sizeClass = (size + BLOCK_ALIGN - 1) / BLOCK_ALIGN;
		if (FreeBlock* block = s_free[sizeClass])
		{
			s_free[sizeClass] = block->next;
			return block;
		}
		const size_t blockSize = sizeClass * BLOCK_ALIGN;
		if (s_chunkLeft < blockSize)
		{
			s_chunk = static_cast<std::byte*>(::operator new(CHUNK_SIZE, std::align_val_t(BLOCK_ALIGN)));
			s_chunkLeft = CHUNK_SIZE;
		}
		void* result = s_chunk;
		s_chunk += blockSize;
		s_chunkLeft -= blockSize;
		return result;
	}

	inline void Free(void* ptr, size_t size)
	{
		if (size > BLOCK_MAX)
		{
			::operator delete(ptr);
			return;
		}
		const size_t sizeClass = (size + BLOCK_ALIGN - 1) / BLOCK_ALIGN;
		FreeBlock* block = static_cast<FreeBlock*>(ptr);
		block->next = s_free[sizeClass];
		s_free[sizeClass] = block;
	}
}

template<typename T>
struct IMLRAPoolAllocator
{
	using value_type = T;
	static_assert(alignof(T) <= IMLRAPool::BLOCK_ALIGN);

	IMLRAPoolAllocator() = default;
	template<typename U>
	IMLRAPoolAllocator(const IMLRAPoolAllocator<U>&) {}

	T* allocate(size_t count) { return static_cast<T*>(IMLRAPool::Allocate(count * sizeof(T))); }
	void deallocate(T* ptr, size_t count) { IMLRAPool::Free(ptr, count * sizeof(T)); }

	template<typename U>
	bool operator==(const IMLRAPoolAllocator<U>&) const { return true; }
	template<typename U>
	bool operator!=(const IMLRAPoolAllocator<U>&) const { return false; }
};

// One bit for every register in every segment
class IMLRASegmentRegisterBits
{
public:
	void Init(size_t segmentCount, size_t registerCount)
	{
		m_words = (registerCount + 63) / 64;
		m_bits.assign(segmentCount * m_words, 0);
	}

	void Set(size_t segmentIndex, size_t regId)
	{
		m_bits[segmentIndex * m_words + regId / 64] |= uint64_t(1) << (regId % 64);
	}

	void Clear(size_t segmentIndex, size_t regId)
	{
		m_bits[segmentIndex * m_words + regId / 64] &= ~(uint64_t(1) << (regId % 64));
	}

	bool Has(size_t segmentIndex, size_t regId) const
	{
		return (m_bits[segmentIndex * m_words + regId / 64] >> (regId % 64)) & 1;
	}

	size_t WordCount() const { return m_words; }
	uint64_t* Row(size_t segmentIndex) { return m_bits.data() + segmentIndex * m_words; }
	const uint64_t* Row(size_t segmentIndex) const { return m_bits.data() + segmentIndex * m_words; }

private:
	size_t m_words{};
	std::vector<uint64_t> m_bits;
};
