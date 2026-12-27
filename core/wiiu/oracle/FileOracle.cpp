// SPDX-License-Identifier: GPL-3.0-or-later
// `files`: the shapes of the Mii faces. A game that brings them gives them to all games, a stand-in or a broken file never
// takes the place of real ones. A development tool for the device's shell, never part of the app.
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
		return wrong != 0;
	}
} // namespace oracle
