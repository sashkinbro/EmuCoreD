// SPDX-License-Identifier: GPL-3.0-or-later
// Puts packs that change the game's code into an empty module of every version they name, and takes them out again.
// A development tool for the device's shell, never part of the app.
#include "Oracle.h"

#include "Cafe/GraphicPack/GraphicPack2.h"
#include "Cafe/GraphicPack/GraphicPack2Patches.h"
#include "Cafe/HW/Espresso/Recompiler/PPCRecompiler.h"
#include "Cafe/HW/MMU/MMU.h"
#include "Cafe/OS/RPL/rpl.h"
#include "Cafe/OS/RPL/rpl_structs.h"
#include "Common/FileStream.h"
#include "util/IniParser/IniParser.h"

#include <cstring>
#include <fstream>
#include <regex>

namespace oracle
{
	namespace
	{
		template<auto Method>
		struct Reach
		{
			friend void LoadPatches(GraphicPack2& pack) { (pack.*Method)(); }
		};
		void LoadPatches(GraphicPack2& pack);
		template struct Reach<&GraphicPack2::LoadPatchFiles>;

		constexpr uint32 kText = 0x02000000, kTextSize = 0x02000000, kData = 0x10000000, kDataSize = 0x02000000;

		std::set<uint32> Versions(const fs::path& folder)
		{
			std::set<uint32> result;
			for (const auto& entry : fs::directory_iterator(folder))
			{
				if (entry.path().extension() != ".asm")
					continue;
				std::ifstream file(entry.path());
				for (std::string line; std::getline(file, line);)
				{
					if (line.find("moduleMatches") == std::string::npos)
						continue;
					static const std::regex number("0x[0-9A-Fa-f]+");
					for (std::sregex_iterator it(line.begin(), line.end(), number), end; it != end; ++it)
						result.insert((uint32)strtoul(it->str().c_str(), nullptr, 16));
				}
			}
			return result;
		}

		// a mark that differs from word to word: what is not put back shows
		uint32 Mark(uint32 address) { return address * 2654435761u | 1; }
		void Fill(uint32 start, uint32 size)
		{
			for (uint32 at = start; at < start + size; at += 4)
				*(uint32*)(memory_base + at) = Mark(at);
		}
		uint32 Changed(uint32 start, uint32 size)
		{
			uint32 count = 0;
			for (uint32 at = start; at < start + size; at += 4)
				count += *(uint32*)(memory_base + at) != Mark(at);
			return count;
		}
	} // namespace

	int RunCheats(const Settings& settings)
	{
		memory_init();
		mmuRange_CODECAVE.mapMem();
		mmuRange_TEXT_AREA.mapMem();
		mmuRange_MEM2.mapMem();
		PPCRecompiler_init();
		Fill(kText, kTextSize);
		Fill(kData, kDataSize);

		uint32 packs = 0, versions = 0, bad = 0;
		std::vector<fs::path> folders;
		for (const auto& entry : fs::directory_iterator(fs::current_path() / "cheats"))
			if (entry.is_directory() && _pathToUtf8(entry.path().filename()).find(settings.filter) != std::string::npos)
				folders.push_back(entry.path());
		std::sort(folders.begin(), folders.end());
		for (const auto& folder : folders)
		{
			const auto name = _pathToUtf8(folder.filename());
			const auto wrong = [&](uint32 version, const char* what) {
				bad++;
				printf("%s %08x: %s\n", name.c_str(), version, what);
			};
			packs++;
			std::ifstream file(folder / "rules.txt", std::ios::binary);
			std::string text((std::istreambuf_iterator<char>(file)), {});
			std::unique_ptr<GraphicPack2> pack;
			try
			{
				IniParser rules({text.data(), text.size()}, name);
				rules.NextSection(); // to [Definition]
				pack = std::make_unique<GraphicPack2>(folder / "rules.txt", rules);
			}
			catch (const std::exception& error)
			{
				wrong(0, error.what());
				continue;
			}
			LoadPatches(*pack);
			if (!pack->HasPatches())
			{
				wrong(0, "the patch could not be read");
				continue;
			}
			for (const uint32 version : Versions(folder))
			{
				versions++;
				RPLModule module{};
				module.moduleName = "game";
				module.patchCRC = version;
				for (const auto [start, size] : {std::pair{kText, kTextSize}, std::pair{kData, kDataSize}})
				{
					RPLFileSectionEntry section{};
					section.virtualAddress = start;
					section.sectionSize = size;
					module.sectionTable.push_back(section);
					module.sectionAddressTable.push_back({memory_base + start});
				}
				pack->ApplyPatchesForModule(&module);
				bool all = true;
				uint32 matching = 0;
				for (auto* group : pack->GetPatchGroups())
					if (group->matchesCRC(version))
						matching++, all &= group->isApplied();
				if (!matching || !all)
					wrong(version, "not applied");
				else if (!Changed(kText, kTextSize) && !Changed(kData, kDataSize))
					wrong(version, "changed nothing in the game");
				pack->RevertPatchesForModule(&module);
				if (const uint32 left = Changed(kText, kTextSize) + Changed(kData, kDataSize))
				{
					wrong(version, fmt::format("{} words not put back", left).c_str());
					Fill(kText, kTextSize);
					Fill(kData, kDataSize);
				}
				for (auto* group : pack->GetPatchGroups())
					if (group->matchesCRC(version) && group->getCodeCaveBase())
						RPLLoader_ReleaseCodeCaveMem(MEMPTR<void>(group->getCodeCaveBase()));
			}
		}
		printf("%u packs, %u versions, %u wrong\n", packs, versions, bad);
		return bad || !packs ? 1 : 0;
	}
} // namespace oracle
