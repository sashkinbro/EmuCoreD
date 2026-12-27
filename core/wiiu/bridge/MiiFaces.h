// SPDX-License-Identifier: GPL-3.0-or-later
// The shapes of the Mii faces lie in system files of the console, which games open by themselves. The app has none and may
// not carry them: a file with only the header stands in, and with it games start, but Miis have no heads. Some games (Wii
// Party U) bring the files along. Then the user's own copy is kept for all their other games.
// Each file exists twice, and a game asks for one of them: "LG" has the same shapes with pictures for games that light in
// linear colours (Nintendo Land). While only one of the two is known, it serves for both.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <vector>

namespace emucored
{
	constexpr const char* kMiiFaceFiles[] = {"FFLResMiddle.dat", "FFLResMiddleLG.dat", "FFLResHigh.dat", "FFLResHighLG.dat"};
	constexpr const char* kMiiFaceFolder = "sys/title/0005001b/10056000/content";
	constexpr size_t kMiiFaceHeader = 16; // "FFRA", version, size of the largest part, size of all parts unpacked
	constexpr size_t kMiiFaceStandIn = 0x8000;

	// Real shapes, not a stand-in and not another file
	inline bool HasMiiFaces(std::span<const uint8_t> header, uint64_t fileSize)
	{
		constexpr uint8_t kStart[] = {'F', 'F', 'R', 'A', 0, 7, 0, 0}, kNone[8]{};
		return header.size() >= kMiiFaceHeader && fileSize > kMiiFaceStandIn && std::memcmp(header.data(), kStart, sizeof(kStart)) == 0 &&
			   std::memcmp(header.data() + 8, kNone, 4) != 0 && std::memcmp(header.data() + 12, kNone, 4) != 0;
	}

	inline bool HasMiiFaces(const std::filesystem::path& file)
	{
		std::error_code ec;
		const auto size = std::filesystem::file_size(file, ec);
		std::array<uint8_t, kMiiFaceHeader> header{};
		std::ifstream in(file, std::ios::binary);
		return !ec && in.read((char*)header.data(), header.size()) && HasMiiFaces(header, size);
	}

	// Whole or not at all: a game may be closed while a file of nine megabytes is written
	inline bool WriteMiiFaces(const std::filesystem::path& file, std::span<const uint8_t> data)
	{
		std::error_code ec;
		auto part = file;
		part += ".part";
		{
			std::ofstream out(part, std::ios::binary | std::ios::trunc);
			out.write((const char*)data.data(), (std::streamsize)data.size());
			out.close();
			if (!out)
			{
				std::filesystem::remove(part, ec);
				return false;
			}
		}
		std::filesystem::rename(part, file, ec);
		return !ec;
	}

	inline void WriteMiiFaceStandIns(const std::filesystem::path& folder)
	{
		std::error_code ec;
		std::vector<uint8_t> empty(kMiiFaceStandIn);
		std::memcpy(empty.data(), "FFRA\0\7", 6);
		for (const char* name : kMiiFaceFiles)
			if (!std::filesystem::exists(folder / name, ec))
				WriteMiiFaces(folder / name, empty);
	}

	inline std::optional<std::vector<uint8_t>> ReadMiiFaces(const std::filesystem::path& file)
	{
		if (!HasMiiFaces(file))
			return {};
		std::error_code ec;
		std::vector<uint8_t> data(std::filesystem::file_size(file, ec));
		std::ifstream in(file, std::ios::binary);
		if (ec || !in.read((char*)data.data(), (std::streamsize)data.size()))
			return {};
		return data;
	}

	// read(name): the file of the game, if it has one. Returns how many files were kept
	template<typename TRead>
	int KeepMiiFaces(const std::filesystem::path& folder, TRead&& read)
	{
		int kept = 0;
		const auto size = [&](size_t i) {
			std::error_code ec;
			return std::filesystem::file_size(folder / kMiiFaceFiles[i], ec);
		};
		for (size_t i = 0; i < std::size(kMiiFaceFiles); i++)
		{
			const auto file = folder / kMiiFaceFiles[i];
			// of the same size as the other one: it may only serve for it
			if (HasMiiFaces(file) && size(i) != size(i ^ 1))
				continue;
			const std::optional<std::vector<uint8_t>> data = read(kMiiFaceFiles[i]);
			if (data && HasMiiFaces(*data, data->size()) && ReadMiiFaces(file) != data && WriteMiiFaces(file, *data))
				kept++;
		}
		for (size_t i = 0; i < std::size(kMiiFaceFiles); i++)
		{
			const auto file = folder / kMiiFaceFiles[i];
			if (HasMiiFaces(file))
				continue;
			if (const auto other = ReadMiiFaces(folder / kMiiFaceFiles[i ^ 1]); other && WriteMiiFaces(file, *other))
				kept++;
		}
		return kept;
	}
} // namespace emucored
