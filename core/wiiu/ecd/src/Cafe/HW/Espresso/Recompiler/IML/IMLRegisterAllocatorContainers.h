// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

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
