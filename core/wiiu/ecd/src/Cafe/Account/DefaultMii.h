// SPDX-License-Identifier: GPL-3.0-or-later
// The Mii of an account that has none of its own: an ordinary face. Games draw it as the player (Nintendo Land, Wii Party U).
// The layout is the one in which the console keeps a Mii: 96 bytes, little endian, the checksum at the end big endian.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace emucored
{
	using MiiData = std::array<uint8_t, 96>;

	namespace mii
	{
		constexpr size_t kId = 0x0C, kLooks = 0x18, kName = 0x1A, kNameLength = 10, kHeight = 0x2E, kFace = 0x30, kChecksum = 0x5E;

		inline uint16_t Checksum(const MiiData& mii)
		{
			uint32_t crc = 0;
			for (size_t i = 0; i < mii.size(); i++)
				for (int bit = 7; bit >= 0; bit--)
				{
					const uint32_t next = i < kChecksum ? (mii[i] >> bit) & 1 : 0;
					crc = (crc << 1) | next;
					if (crc & 0x10000)
						crc ^= 0x11021;
				}
			return (uint16_t)crc;
		}

		inline bool HasRightChecksum(const MiiData& mii)
		{
			return Checksum(mii) == ((mii[kChecksum] << 8) | mii[kChecksum + 1]);
		}
	} // namespace mii

	// id: any ten bytes that tell this Mii from others
	inline MiiData MakeDefaultMii(std::u16string_view name, const std::array<uint8_t, 10>& id)
	{
		MiiData mii{};
		const auto put16 = [&](size_t at, uint32_t value) {
			mii[at] = (uint8_t)value;
			mii[at + 1] = (uint8_t)(value >> 8);
		};
		const auto put32 = [&](size_t at, uint32_t value) {
			put16(at, value & 0xFFFF);
			put16(at + 2, value >> 16);
		};
		mii[0] = 3;	   // version of the layout
		mii[3] = 0x40; // made on a Wii U
		std::memcpy(&mii[4], id.data(), 8);
		std::memcpy(&mii[mii::kId], id.data(), id.size());
		mii[mii::kId] = (mii[mii::kId] & 0x0F) | 0xD0; // an ordinary Mii, not a special one with golden trousers
		put16(mii::kLooks, 5 << 10);					 // a man, no birthday, blue as the favourite colour
		for (size_t i = 0; i < std::min(name.size(), mii::kNameLength); i++)
			put16(mii::kName + i * 2, name[i]);
		mii[mii::kHeight] = mii[mii::kHeight + 1] = 64; // height and build in the middle
		mii[mii::kFace] = 0;							// shape and colour of the face
		mii[0x32] = 33;									// hair
		mii[0x33] = 1;
		put32(0x34, 2 | 0 << 6 | 4 << 9 | 3 << 13 | 4 << 16 | 2 << 21 | 12 << 25); // eyes: type, colour, size, stretch, turn, distance, place
		put32(0x38, 6 | 1 << 5 | 4 << 8 | 3 << 12 | 6 << 16 | 2 << 21 | 10 << 25); // eyebrows: the same
		put16(0x3C, 1 | 4 << 5 | 9 << 9);										   // nose: type, size, place
		put16(0x3E, 23 | 0 << 6 | 4 << 9 | 3 << 13);							   // mouth: type, colour, size, stretch
		put16(0x40, 13);														   // its place, no moustache
		put16(0x42, 0 | 0 << 3 | 4 << 6 | 10 << 10);							   // no beard
		put16(0x44, 0 | 0 << 4 | 4 << 7 | 10 << 11);							   // no glasses
		put16(0x46, 0 | 4 << 1 | 2 << 5 | 20 << 10);							   // no mole
		const uint16_t checksum = mii::Checksum(mii);
		mii[mii::kChecksum] = (uint8_t)(checksum >> 8);
		mii[mii::kChecksum + 1] = (uint8_t)checksum;
		return mii;
	}

	// Earlier versions filled every field with a one: no eyes, tiny glasses and a beard. Such a Mii was never made by anybody
	inline bool IsFilledWithOnes(const MiiData& mii)
	{
		for (size_t i = mii::kFace; i < mii.size() - 2; i += 2)
			if (mii[i] != 1 || (mii[i + 1] != 0 && i != 0x3A))
				return false;
		return true;
	}
} // namespace emucored
