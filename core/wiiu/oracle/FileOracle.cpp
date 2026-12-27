// SPDX-License-Identifier: GPL-3.0-or-later
// `files`: the shapes of the Mii faces. A game that brings them gives them to all games, a stand-in or a broken file never
// takes the place of real ones. The Mii of an account has a face, and the area
// of the console's system libraries can be read. A development tool for the device's shell, never part of the app.
#include "Common/precompiled.h"
#include "Cafe/Account/DefaultMii.h"
#include "Cafe/HW/MMU/MMU.h"
#include "Oracle.h"

#include "bridge/MiiFaces.h"

#include <string_view>

namespace oracle
{
	int RunFiles(const Settings&)
	{
		using namespace emucored;
		namespace fs = std::filesystem;
		std::error_code ec;
		const fs::path folder = "/data/local/tmp/ecdo/faces";
		const auto clear = [&] {
			for (const char* name : kMiiFaceFiles)
				fs::remove(folder / name, ec);
		};
		clear();
		fs::create_directories(folder, ec);
		int wrong = 0;
		const auto check = [&](const char* what, bool right) {
			printf("files: %s %s\n", what, right ? "same" : "DIFFERS");
			wrong += !right;
		};
		using Data = std::optional<std::vector<uint8_t>>;
		// every file has a size of its own, as the real ones do
		const auto real = [](std::string_view name) {
			std::vector<uint8_t> data(200000 + name.size() * 16, 0x55);
			std::memcpy(data.data(), "FFRA\0\7\0\0\0\0\xcc\x0c\0\xcd\x5f\x60", 16);
			return data;
		};
		const auto isLinear = [](std::string_view name) { return name.find("LG") != name.npos; };
		const auto none = [](const char*) -> Data { return {}; };
		const auto cut = [&](const char* name) -> Data { auto data = real(name); data.resize(20000); return data; };
		const auto other = [](const char*) -> Data { return std::vector<uint8_t>(200000, 0x55); };
		const auto plain = [&](const char* name) -> Data { return isLinear(name) ? Data{} : real(name); };
		const auto linear = [&](const char* name) -> Data { return isLinear(name) ? real(name) : Data{}; };
		const auto holds = [&](const char* name, const char* of) { return ReadMiiFaces(folder / name) == Data(real(of)); };

		WriteMiiFaceStandIns(folder);
		bool standIns = true;
		for (const char* name : kMiiFaceFiles)
			standIns &= fs::file_size(folder / name, ec) == kMiiFaceStandIn && !HasMiiFaces(folder / name);
		check("stand-ins are there for each name and have no faces", standIns);
		check("a game without faces, with a short file or another one", KeepMiiFaces(folder, none) + KeepMiiFaces(folder, cut) + KeepMiiFaces(folder, other) == 0);
		check("a game with the plain files gives all four", KeepMiiFaces(folder, plain) == 4 && holds("FFLResHigh.dat", "FFLResHigh.dat") &&
			holds("FFLResMiddleLG.dat", "FFLResMiddle.dat") && holds("FFLResHighLG.dat", "FFLResHigh.dat"));
		check("the same game again writes nothing", KeepMiiFaces(folder, plain) == 0);
		check("the true files for linear colours take the place of the copies", KeepMiiFaces(folder, linear) == 2 && holds("FFLResMiddleLG.dat", "FFLResMiddleLG.dat") &&
			holds("FFLResMiddle.dat", "FFLResMiddle.dat"));
		bool wasRead = false;
		check("faces that are all there are not read again", KeepMiiFaces(folder, [&](const char* name) -> Data { wasRead = true; return real(name); }) == 0 && !wasRead);
		WriteMiiFaceStandIns(folder);
		check("a new start leaves them alone", holds("FFLResHigh.dat", "FFLResHigh.dat") && holds("FFLResHighLG.dat", "FFLResHighLG.dat"));
		clear();
		WriteMiiFaceStandIns(folder);
		check("a game with only the linear files gives all four", KeepMiiFaces(folder, linear) == 4 && holds("FFLResHigh.dat", "FFLResHighLG.dat"));
		clear();
		fs::remove(folder, ec);

		// as an earlier version made it: every field a one, no eyes in the face
		MiiData ones{0x01, 0x00, 0x01, 0x10, 0x00, 0x00, 0xd7, 0x3e, 0x03, 0x00, 0x34, 0x33, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
			'd', 0, 'e', 0, 'f', 0, 'a', 0, 'u', 0, 'l', 0, 't', 0};
		for (size_t i = 0x2E; i < ones.size(); i += 2)
			ones[i] = 1;
		ones[0x3B] = 6;
		check("the checksum of a Mii is the console's", mii::HasRightChecksum(ones));
		const auto standard = MakeDefaultMii(u"Player and more", {0x33, 0x5d, 0xfb, 0x01, 0x46, 0xf3, 0xf8, 0x66, 0x5b, 0xeb});
		const auto field = [&](size_t at, int shift, int bits) { return ((standard[at] | standard[at + 1] << 8 | standard[at + 2] << 16 | (uint32_t)standard[at + 3] << 24) >> shift) & ((1u << bits) - 1); };
		check("the standard Mii holds together", mii::HasRightChecksum(standard) && standard[0] == 3 && standard[mii::kId] >> 4 == 0xD &&
			std::memcmp(&standard[mii::kName], u"Player and", 20) == 0);
		check("it has eyes, brows, a nose and a mouth in their places, and no beard or glasses", field(0x34, 9, 4) == 4 && field(0x34, 25, 5) == 12 && field(0x38, 8, 4) == 4 &&
			field(0x38, 25, 5) == 10 && field(0x3C, 5, 4) == 4 && field(0x3C, 9, 5) == 9 && field(0x3E, 9, 4) == 4 && field(0x40, 0, 5) == 13 &&
			field(0x40, 5, 3) == 0 && field(0x42, 0, 3) == 0 && field(0x44, 0, 4) == 0);
		check("a Mii of ones is told from a real one", IsFilledWithOnes(ones) && !IsFilledWithOnes(standard));

		memory_init();
		uint32_t bits = memory_mapSystemLibraries() ? 0 : 1;
		if (!bits)
			for (uint32 at = MEMORY_SYSTEM_LIBRARIES_ADDR; at < MEMORY_SYSTEM_LIBRARIES_ADDR + MEMORY_SYSTEM_LIBRARIES_SIZE; at += 4)
				bits |= memory_readU32(at);
		check("the area of the system libraries reads as zeros (Wii Fit U)", bits == 0);
		return wrong != 0;
	}
} // namespace oracle
