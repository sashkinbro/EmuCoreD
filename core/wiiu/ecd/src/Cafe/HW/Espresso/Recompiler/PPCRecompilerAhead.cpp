// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 EmuCore Team
#include "PPCRecompilerAhead.h"
#include "PPCRecompiler.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "Cafe/OS/RPL/rpl.h"
#include "Cafe/OS/RPL/rpl_structs.h"
#include "config/ActiveSettings.h"
#include "util/helpers/helpers.h"

#include <fstream>
#include <map>
#include <set>
#include <thread>

void PPCRecompiler_markForTranslation(std::span<const uint32> addresses);
bool PPCRecompiler_translateMarked(uint32 address);

namespace PPCRecompilerAhead
{
	namespace
	{
		constexpr uint32 FILE_MAGIC = 0x46444345; // "ECDF"
		constexpr uint32 FILE_VERSION = 1;
		constexpr auto SAVE_INTERVAL = std::chrono::seconds(30);

		// a module by its name and content
		using ModuleKey = std::pair<std::string, uint32>;

		struct LoadedModule
		{
			ModuleKey key;
			uint32 start, end; // of its code
		};

		std::mutex s_listMutex; // for the next five
		std::map<ModuleKey, std::set<uint32>> s_known; // offsets from the start of the module's code
		std::vector<LoadedModule> s_modules;
		fs::path s_path; // empty while no title runs
		bool s_isChanged = false;
		std::chrono::steady_clock::time_point s_savedAt;

		std::mutex s_threadMutex; // for the next four, which the threads read
		std::vector<std::thread> s_threads;
		std::vector<uint32> s_addresses;
		uint32 s_threadCount;
		std::chrono::steady_clock::time_point s_startTime;

		std::atomic<uint32> s_next{0}, s_done{0}, s_translated{0}, s_total{0}, s_running{0};
		std::atomic<bool> s_stop{false};

		template<typename T>
		bool Read(std::ifstream& file, T& value)
		{
			return (bool)file.read((char*)&value, sizeof(value));
		}

		template<typename T>
		void Write(std::ofstream& file, const T& value)
		{
			file.write((const char*)&value, sizeof(value));
		}

		void Load()
		{
			std::ifstream file(s_path, std::ios::binary);
			uint32 magic, version, moduleCount;
			if (!file || !Read(file, magic) || !Read(file, version) || !Read(file, moduleCount) || magic != FILE_MAGIC || version != FILE_VERSION)
				return;
			for (uint32 i = 0; i < moduleCount; i++)
			{
				uint32 nameLength, checksum, count;
				if (!Read(file, nameLength) || nameLength > 1024)
					return;
				std::string name(nameLength, 0);
				if (!file.read(name.data(), nameLength) || !Read(file, checksum) || !Read(file, count) || count > MEMORY_CODEAREA_SIZE / 4)
					return;
				std::vector<uint32> offsets(count);
				if (!file.read((char*)offsets.data(), count * sizeof(uint32)))
					return;
				s_known[{name, checksum}].insert(offsets.begin(), offsets.end());
			}
		}

		void WriteList()
		{
			s_savedAt = std::chrono::steady_clock::now();
			if (!s_isChanged || s_path.empty())
				return;
			std::error_code ec;
			fs::create_directories(s_path.parent_path(), ec);
			fs::path unfinished = s_path;
			unfinished += ".tmp";
			{
				std::ofstream file(unfinished, std::ios::binary | std::ios::trunc);
				Write(file, FILE_MAGIC);
				Write(file, FILE_VERSION);
				Write(file, (uint32)s_known.size());
				for (const auto& [module, offsets] : s_known)
				{
					Write(file, (uint32)module.first.size());
					file.write(module.first.data(), module.first.size());
					Write(file, module.second);
					Write(file, (uint32)offsets.size());
					for (uint32 offset : offsets)
						Write(file, offset);
				}
				if (!file.flush())
					return;
			}
			fs::rename(unfinished, s_path, ec);
			s_isChanged = (bool)ec;
		}

		// the known addresses in modules that were not there the last time
		std::vector<uint32> FindNew()
		{
			std::lock_guard lock(s_listMutex);
			std::vector<uint32> addresses;
			if (s_path.empty())
				return addresses;
			std::vector<LoadedModule> modules;
			for (const RPLModule* module : RPLLoader_GetModuleList())
			{
				if (!module->regionMappingBase_text || module->regionSize_text == 0)
					continue;
				const uint32 start = module->regionMappingBase_text.GetMPTR();
				LoadedModule& loaded = modules.emplace_back(LoadedModule{{module->moduleName, module->patchCRC}, start, start + module->regionSize_text});
				if (std::any_of(s_modules.begin(), s_modules.end(), [&](const LoadedModule& m) { return m.key == loaded.key && m.start == start; }))
					continue;
				if (const auto it = s_known.find(loaded.key); it != s_known.end())
					for (uint32 offset : it->second)
						if (offset < module->regionSize_text)
							addresses.push_back(start + offset);
			}
			s_modules = std::move(modules);
			return addresses;
		}

		void Work()
		{
			SetThreadName("PPCRecAhead");
			while (!s_stop)
			{
				const uint32 index = s_next.fetch_add(1);
				if (index >= s_addresses.size())
					break;
				if (PPCRecompiler_translateMarked(s_addresses[index]))
					s_translated.fetch_add(1);
				s_done.fetch_add(1);
			}
			if (s_running.fetch_sub(1) == 1)
				ecdLog_log(LogType::Force, "Recompiler: {} functions with {} known entries translated ahead in {} ms by {} threads", s_translated.load(), s_addresses.size(),
						   std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - s_startTime).count(), s_threadCount);
			s_running.notify_all();
		}

		void End()
		{
			for (std::thread& thread : s_threads)
				thread.join();
			s_threads.clear();
		}

		void Begin()
		{
			std::lock_guard lock(s_threadMutex);
			if (!ppcRecompilerInstanceData || PerfLog::Tunable("jit_ahead", 1) == 0)
				return;
			std::vector<uint32> addresses = FindNew();
			if (addresses.empty())
				return;
			End();
			s_addresses = std::move(addresses);
			PPCRecompiler_markForTranslation(s_addresses);
			s_total = (uint32)s_addresses.size();
			s_next = s_done = s_translated = 0;
			s_startTime = std::chrono::steady_clock::now();
			s_threadCount = std::clamp<uint32>((uint32)PerfLog::Tunable("jit_ahead_threads", std::thread::hardware_concurrency()), 1, 8);
			s_running = s_threadCount;
			s_threads.reserve(s_threadCount);
			for (uint32 i = 0; i < s_threadCount; i++)
				s_threads.emplace_back(Work);
		}
	}

	void Open(uint64 titleId)
	{
		{
			std::lock_guard lock(s_listMutex);
			s_known.clear();
			s_modules.clear();
			s_isChanged = false;
			s_savedAt = std::chrono::steady_clock::now();
			s_path = ActiveSettings::GetCachePath("functions/{:016x}.bin", titleId);
			Load();
		}
		s_stop = false;
		Begin();
	}

	void Close()
	{
		s_stop = true;
		{
			std::lock_guard lock(s_threadMutex);
			End();
		}
		std::lock_guard lock(s_listMutex);
		WriteList();
		s_path.clear();
	}

	void ModulesLoaded()
	{
		Begin();
		for (uint32 running; (running = s_running) != 0;)
			s_running.wait(running);
	}

	bool GetProgress(Progress& progress)
	{
		progress = {s_done, s_total};
		return s_running != 0;
	}

	void Remember(std::span<const uint32> addresses)
	{
		std::lock_guard lock(s_listMutex);
		for (uint32 address : addresses)
		{
			const auto module = std::find_if(s_modules.begin(), s_modules.end(), [&](const LoadedModule& m) { return address >= m.start && address < m.end; });
			if (module != s_modules.end() && s_known[module->key].insert(address - module->start).second)
				s_isChanged = true;
		}
	}

	void Save()
	{
		std::lock_guard lock(s_listMutex);
		WriteList();
	}

	void SaveIfDue()
	{
		std::lock_guard lock(s_listMutex);
		if (s_isChanged && std::chrono::steady_clock::now() - s_savedAt >= SAVE_INTERVAL)
			WriteList();
	}
}
