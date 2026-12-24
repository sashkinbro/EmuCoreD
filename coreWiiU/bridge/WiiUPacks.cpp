// SPDX-License-Identifier: GPL-3.0-or-later
// The community graphic packs that lie in the "graphicPacks" folder. If the game has a pack for its resolution, that one
// changes it, because it also corrects the game's own effects. Otherwise ResolutionScale does.
#include "ResolutionScale.h"
#include "WiiUBridge.h"

#include "Cafe/GraphicPack/GraphicPack2.h"

#include "Cafe/GraphicPack/GraphicPack2Patches.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Cafe/HW/MMU/MMU.h"
#include "Common/FileStream.h"
#include "config/ActiveSettings.h"
#include "util/IniParser/IniParser.h"

#include <charconv>
#include <fstream>
#include <mutex>
#include <thread>

namespace emucored
{
	namespace
	{
		using Pack = std::shared_ptr<GraphicPack2>;

		double Variable(const GraphicPack2& pack, const GraphicPack2::Preset& preset, std::string_view name)
		{
			for (const auto& [key, value] : preset.variables)
				if (key == name)
					return value.second;
			// not every preset repeats the values of the default one
			for (const auto& other : pack.GetPresets())
				if (other->is_default && other->category == preset.category)
					for (const auto& [key, value] : other->variables)
						if (key == name)
							return value.second;
			return 0;
		}

		bool ApplyResolution(uint64_t titleId, double scale)
		{
			Pack bestPack;
			GraphicPack2::PresetPtr bestPreset;
			double bestDistance = 0;
			for (const auto& pack : GraphicPack2::GetGraphicPacks())
			{
				if (pack->IsUniversal() || !pack->ContainsTitleId(titleId))
					continue;
				for (const auto& preset : pack->GetPresets())
				{
					// 16:9 only: other shapes need a second pack that changes the game's camera
					const double width = Variable(*pack, *preset, "$width"), height = Variable(*pack, *preset, "$height");
					const double gameHeight = Variable(*pack, *preset, "$gameHeight");
					if (width <= 0 || height <= 0 || gameHeight <= 0 || std::abs(width / height - 16.0 / 9.0) > 0.03)
						continue;
					const double distance = std::abs(height / gameHeight - scale);
					if (!bestPreset || distance < bestDistance)
						bestPack = pack, bestPreset = preset, bestDistance = distance;
				}
			}
			if (!bestPack)
				return false;
			bestPack->SetActivePreset(bestPreset->category, bestPreset->name);
			bestPack->ValidatePresetSelections();
			bestPack->SetEnabled(true);
			PostEvent(Event::PackApplied, 1, 0, fmt::format("{}\n{}", bestPack->GetName(), bestPreset->name));
			return true;
		}

		Pack FindPack(std::string_view path)
		{
			for (const auto& pack : GraphicPack2::GetGraphicPacks())
				if (const auto name = pack->GetNormalizedPathString(); name == path || name == fmt::format("graphicPacks/{}/rules.txt", path))
					return pack;
			return nullptr;
		}
	} // namespace

	void ApplyGraphicPacks(uint64_t titleId)
	{
		// One pack per line, its folder below "graphicPacks", then its choices: path<TAB>category=preset<TAB>...
		const std::string list = OptionValue("graphics_packs");
		for (size_t at = 0; at < list.size();)
		{
			const auto end = std::min(list.find('\n', at), list.size());
			std::string_view line = std::string_view(list).substr(at, end - at);
			at = end + 1;
			auto next = [&line] {
				const auto tab = std::min(line.find('\t'), line.size());
				const auto part = line.substr(0, tab);
				line.remove_prefix(std::min(tab + 1, line.size()));
				return part;
			};
			const auto path = next();
			const auto pack = FindPack(path);
			if (!pack)
			{
				if (!path.empty())
					PostEvent(Event::PackApplied, 0, 0, std::string(path));
				continue;
			}
			while (!line.empty())
			{
				const auto choice = next();
				const auto equals = choice.find('=');
				if (equals != std::string_view::npos)
					pack->SetActivePreset(choice.substr(0, equals), choice.substr(equals + 1));
			}
			pack->ValidatePresetSelections();
			pack->SetEnabled(true);
		}

		const double resolution = std::strtod(OptionValue("resolution").c_str(), nullptr);
		SetResolutionScale(resolution == 1.0 || ApplyResolution(titleId, resolution) ? 1.0 : resolution);
	}
	namespace
	{
		// A cheat is a pack that holds nothing but changes to the game's code. The list of active packs is read by the
		// render thread at any time and only grows at the start, so cheats stay out of it and are switched directly.
		template<auto Method>
		struct Switch
		{
			friend bool SwitchOn(GraphicPack2& pack, std::integral_constant<int, 1>) { return (pack.*Method)(); }
		};
		template<auto Method>
		struct SwitchBack
		{
			friend bool SwitchOff(GraphicPack2& pack, std::integral_constant<int, 2>) { return (pack.*Method)(); }
		};
		bool SwitchOn(GraphicPack2& pack, std::integral_constant<int, 1>);
		bool SwitchOff(GraphicPack2& pack, std::integral_constant<int, 2>);
		template struct Switch<&GraphicPack2::Activate>;
		template struct SwitchBack<&GraphicPack2::Deactivate>;

		std::mutex s_cheatMutex;
		std::vector<Pack> s_cheats;

		Pack LoadCheat(const fs::path& folder)
		{
			const auto rulesPath = folder / "rules.txt";
			const std::unique_ptr<FileStream> file(FileStream::openFile2(rulesPath));
			if (!file)
				return nullptr;
			std::vector<uint8> text;
			file->extract(text);
			IniParser rules({(char*)text.data(), text.size()}, _pathToUtf8(rulesPath));
			if (!rules.NextSection()) // to [Definition]
				return nullptr;
			try
			{
				return std::make_shared<GraphicPack2>(rulesPath, rules);
			}
			catch (const std::exception&)
			{
				return nullptr;
			}
		}

		void SwitchCheats()
		{
			std::scoped_lock lock(s_cheatMutex);
			GraphicPack2::WaitUntilReady(); // the game's code is in memory
			// for writing a cheat: perf/tuning.txt dump_code=<MiB> keeps the game's code as it is in memory in perf/code.bin
			if (const auto size = PerfLog::Tunable("dump_code", 0); size > 0 && size <= 64)
				if (std::ofstream file(ActiveSettings::GetUserDataPath("perf/code.bin"), std::ios::binary); file)
					file.write(reinterpret_cast<const char*>(memory_base + 0x02000000), size << 20);
			// the last one first: each holds what stood in its place when it came
			for (auto it = s_cheats.rbegin(); it != s_cheats.rend(); ++it)
				SwitchOff(**it, {});
			s_cheats.clear();
			int without = 0;
			const std::string list = OptionValue("cheats"); // of now, not of when this thread was started
			for (size_t at = 0; at < list.size();)
			{
				const auto end = std::min(list.find('\n', at), list.size());
				const auto folder = list.substr(at, end - at);
				at = end + 1;
				if (folder.empty())
					continue;
				const auto pack = LoadCheat(_utf8ToPath(folder));
				const bool on = pack && SwitchOn(*pack, {});
				if (on)
					s_cheats.push_back(pack);
				bool changed = false;
				if (on)
					for (const auto* group : pack->GetPatchGroups())
						changed |= group->isApplied();
				if (!changed)
					without++;
				cemuLog_log(LogType::Force, "Cheat {}: {}", pack ? pack->GetName() : folder, changed ? "on" : "nothing to change");
			}
			if (without)
				PostEvent(Event::CheatsNotForThisVersion, without);
		}
	} // namespace

	void ApplyCheats()
	{
		std::thread(SwitchCheats).detach();
	}
} // namespace emucored
