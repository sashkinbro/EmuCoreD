// SPDX-License-Identifier: GPL-3.0-or-later
// The console's common key, which opens the title key in a ticket. Discs carry such a ticket as well, so a disc needs
// it besides its own key. It comes from the user's files only: otp.bin of their console, or a line of keys.txt.
#include "Common/precompiled.h"

#include <fstream>
#include <openssl/sha.h>

#include "Cafe/Filesystem/FST/KeyCache.h"
#include "config/ActiveSettings.h"

namespace
{
	// SHA-256 of the key: tells it from the others without the key being here
	constexpr uint8 kCommonKeyHash[SHA256_DIGEST_LENGTH] = {
		0x3b, 0x40, 0x11, 0xe5, 0x84, 0xae, 0x69, 0x4f, 0x59, 0xf4, 0x9d, 0xf1, 0x3a, 0xa5, 0xf4, 0x71,
		0xa4, 0x23, 0x0f, 0xf7, 0xc2, 0xc7, 0x07, 0x83, 0x61, 0xb7, 0xd6, 0x24, 0xb8, 0xee, 0xaa, 0x9b};

	bool IsCommonKey(const uint8* key)
	{
		uint8 hash[SHA256_DIGEST_LENGTH];
		SHA256(key, 16, hash);
		return std::memcmp(hash, kCommonKeyHash, sizeof(hash)) == 0;
	}
} // namespace

bool EmuCoreD_ReadCommonKey(uint8* key)
{
	static std::mutex mutex;
	static std::optional<std::array<uint8, 16>> known;
	std::scoped_lock lock(mutex);
	if (!known)
	{
		std::array<uint8, 16> candidate{};
		std::ifstream otp(ActiveSettings::GetUserDataPath("otp.bin"), std::ios::binary);
		if (otp && otp.seekg(0xE0) && otp.read(reinterpret_cast<char*>(candidate.data()), candidate.size()) && IsCommonKey(candidate.data()))
			known = candidate;
		KeyCache_Prepare();
		for (sint32 i = 0; !known; i++)
		{
			const uint8* listed = KeyCache_GetAES128(i);
			if (!listed)
				return false;
			if (!IsCommonKey(listed))
				continue;
			std::copy_n(listed, candidate.size(), candidate.begin());
			known = candidate;
		}
	}
	std::copy(known->begin(), known->end(), key);
	return true;
}
