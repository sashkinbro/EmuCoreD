// SPDX-License-Identifier: GPL-3.0-or-later
#include "bridge/StateFile.h"

#include <zstd.h>

#include <algorithm>

namespace
{
	constexpr size_t kPieceSize = 4 * 1024 * 1024;
	constexpr size_t kAtOnce = 5;
	constexpr char kMagic[8] = {'E', 'C', 'D', 'W', 'I', 'I', 'U', '1'};

	std::vector<uint8_t> Pack(std::vector<uint8_t> piece)
	{
		std::vector<uint8_t> packed(ZSTD_compressBound(piece.size()));
		ZSTD_CCtx* context = ZSTD_createCCtx();
		ZSTD_CCtx_setParameter(context, ZSTD_c_compressionLevel, 3); // 7 % smaller than 1, a memory of 600 MB still packs in about a second
		ZSTD_CCtx_setParameter(context, ZSTD_c_checksumFlag, 1);
		const size_t size = ZSTD_compress2(context, packed.data(), packed.size(), piece.data(), piece.size());
		ZSTD_freeCCtx(context);
		packed.resize(ZSTD_isError(size) ? 0 : size);
		return packed;
	}

	std::vector<uint8_t> Unpack(std::vector<uint8_t> packed)
	{
		std::vector<uint8_t> piece(kPieceSize);
		const size_t size = ZSTD_decompress(piece.data(), piece.size(), packed.data(), packed.size());
		piece.resize(ZSTD_isError(size) ? 0 : size);
		return piece;
	}
} // namespace

StateFile::StateFile(const std::string& path, bool load) : m_file(std::fopen(path.c_str(), load ? "rb" : "wb"))
{
	if (!m_file)
		return;
	char magic[sizeof(kMagic)]{};
	if (load)
	{
		m_ok = std::fread(magic, sizeof(magic), 1, m_file) == 1 && std::equal(std::begin(magic), std::end(magic), kMagic);
		// a file that is cut off must not take the running game with it
		uint32_t size = 1;
		while (m_ok && size != 0)
			m_ok = std::fread(&size, sizeof(size), 1, m_file) == 1 && std::fseek(m_file, size, SEEK_CUR) == 0;
		std::fseek(m_file, sizeof(kMagic), SEEK_SET);
	}
	else
		m_ok = std::fwrite(kMagic, sizeof(kMagic), 1, m_file) == 1;
}

StateFile::~StateFile()
{
	m_pieces.clear(); // waits for them
	if (m_file)
		std::fclose(m_file);
}

bool StateFile::WriteOldest()
{
	const Piece packed = m_pieces.front().get();
	m_pieces.pop_front();
	const uint32_t size = static_cast<uint32_t>(packed.size());
	m_ok = m_ok && size != 0 && std::fwrite(&size, sizeof(size), 1, m_file) == 1 && std::fwrite(packed.data(), size, 1, m_file) == 1;
	return m_ok;
}

void StateFile::PackPiece()
{
	while (m_pieces.size() >= kAtOnce)
		WriteOldest();
	m_pieces.push_back(std::async(std::launch::async, Pack, std::exchange(m_piece, {})));
}

bool StateFile::Write(const void* data, size_t size)
{
	const uint8_t* from = static_cast<const uint8_t*>(data);
	while (size != 0 && Ok())
	{
		if (m_piece.capacity() < kPieceSize)
			m_piece.reserve(kPieceSize);
		const size_t part = std::min(size, kPieceSize - m_piece.size());
		m_piece.insert(m_piece.end(), from, from + part);
		from += part;
		size -= part;
		if (m_piece.size() == kPieceSize)
			PackPiece();
	}
	return Ok();
}

bool StateFile::Finish()
{
	if (!Ok())
		return false;
	if (!m_piece.empty())
		PackPiece();
	while (!m_pieces.empty())
		WriteOldest();
	const uint32_t end = 0;
	return m_ok = m_ok && std::fwrite(&end, sizeof(end), 1, m_file) == 1 && std::fflush(m_file) == 0;
}

void StateFile::ReadAhead()
{
	while (m_ok && m_pieces.size() < kAtOnce)
	{
		uint32_t size = 0;
		if (std::fread(&size, sizeof(size), 1, m_file) != 1 || size == 0 || size > ZSTD_compressBound(kPieceSize))
			return;
		Piece packed(size);
		if (std::fread(packed.data(), size, 1, m_file) != 1)
			return;
		m_pieces.push_back(std::async(std::launch::async, Unpack, std::move(packed)));
	}
}

bool StateFile::Read(void* data, size_t size)
{
	uint8_t* to = static_cast<uint8_t*>(data);
	while (size != 0 && Ok())
	{
		if (m_used == m_piece.size())
		{
			ReadAhead();
			if (m_pieces.empty())
				return m_ok = false;
			m_piece = m_pieces.front().get();
			m_pieces.pop_front();
			m_used = 0;
			if (m_piece.empty())
				return m_ok = false;
		}
		const size_t part = std::min(size, m_piece.size() - m_used);
		std::copy_n(m_piece.data() + m_used, part, to);
		to += part;
		m_used += part;
		size -= part;
	}
	return Ok();
}
