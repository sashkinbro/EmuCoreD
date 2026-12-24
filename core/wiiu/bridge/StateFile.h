// SPDX-License-Identifier: GPL-3.0-or-later
// The file of a quick save: pieces of 4 MiB, each packed on its own by a thread of its own, so that the gigabyte of a
// game's memory takes about a second. Every piece carries a checksum.
#pragma once

#include "bridge/StateStream.h"

#include <cstdio>
#include <deque>
#include <future>
#include <string>
#include <vector>

class StateFile final : public StateStream::Storage
{
public:
	StateFile(const std::string& path, bool load);
	~StateFile() override;

	bool Ok() const { return m_file != nullptr && m_ok; }
	bool Write(const void* data, size_t size) override;
	bool Read(void* data, size_t size) override;
	// The last pieces, after the last Write. False when the file is not complete.
	bool Finish();

private:
	using Piece = std::vector<uint8_t>;

	void PackPiece();
	bool WriteOldest();
	void ReadAhead();

	std::FILE* m_file = nullptr;
	bool m_ok = true;
	Piece m_piece; // the one being filled or used up
	size_t m_used = 0;
	std::deque<std::future<Piece>> m_pieces;
};
