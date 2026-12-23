// SPDX-License-Identifier: GPL-3.0-or-later
#include "WiiUBridge.h"

#include "Cafe/Filesystem/fsc.h"
#include "Cafe/TitleList/TitleInfo.h"
#include "config/ActiveSettings.h"
#include "util/crypto/aes128.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_TGA
#define STBI_NO_STDIO
#include <stb_image.h>

extern bool sKeyCachePrepared; // KeyCache.cpp
bool EmuCoreD_ReadCommonKey(uint8* key); // WiiUConsoleKey.cpp

namespace emucored
{
	namespace
	{
		std::string RegionName(CafeConsoleRegion region)
		{
			switch (region)
			{
			case CafeConsoleRegion::JPN: return "JPN";
			case CafeConsoleRegion::USA: return "USA";
			case CafeConsoleRegion::EUR: return "EUR";
			case CafeConsoleRegion::CHN: return "CHN";
			case CafeConsoleRegion::KOR: return "KOR";
			case CafeConsoleRegion::TWN: return "TWN";
			default: return ""; // several at once, or none
			}
		}

		void ReadIcon(TitleInfo& title, Probe& probe)
		{
			const auto mount = TitleInfo::GetUniqueTempMountingPath();
			if (!title.Mount(mount, "", FSC_PRIORITY_BASE))
				return;
			auto file = fsc_extractFile(fmt::format("{}meta/iconTex.tga", mount).c_str());
			title.Unmount(mount);
			if (!file || file->size() < 18 || file->size() > 16 * 1024 * 1024)
				return;
			int width = 0, height = 0, channels = 0;
			if (!stbi_info_from_memory(file->data(), static_cast<int>(file->size()), &width, &height, &channels) || width > 1024 || height > 1024)
				return;
			auto* pixels = stbi_load_from_memory(file->data(), static_cast<int>(file->size()), &width, &height, &channels, 4);
			if (!pixels)
				return;
			probe.iconWidth = width;
			probe.iconHeight = height;
			probe.icon.resize(static_cast<size_t>(width) * height);
			for (size_t i = 0; i < probe.icon.size(); i++)
			{
				const auto* p = pixels + i * 4;
				probe.icon[i] = static_cast<int32_t>(static_cast<uint32_t>(p[3]) << 24 | p[0] << 16 | p[1] << 8 | p[2]);
			}
			stbi_image_free(pixels);
		}
	} // namespace

	void InitFiles()
	{
		static std::once_flag once;
		std::call_once(once, [] {
			AES128_init();
			fsc_init();
		});
	}

	Probe ProbeTitle(const std::string& path, bool withIcon)
	{
		static std::mutex mutex; // key cache
		std::scoped_lock lock(mutex);
		InitFiles();
		Probe probe;
		std::error_code ec;
		uint8 commonKey[16];
		sKeyCachePrepared = false; // the user may have added keys.txt since the last look
		TitleInfo title{fs::path(path)};
		if (title.IsValid())
		{
			probe.titleId = title.GetAppTitleId();
			probe.name = title.GetMetaTitleName();
			probe.region = RegionName(title.GetMetaRegion());
			probe.version = title.GetAppTitleVersion();
			switch (title.GetFormat())
			{
			case TitleInfo::TitleDataFormat::HOST_FS: probe.format = "folder"; break;
			case TitleInfo::TitleDataFormat::WUD: probe.format = "disc"; break;
			case TitleInfo::TitleDataFormat::WIIU_ARCHIVE: probe.format = "wua"; break;
			case TitleInfo::TitleDataFormat::NUS: probe.format = "nus"; break;
			case TitleInfo::TitleDataFormat::WUHB: probe.format = "wuhb"; break;
			default: break;
			}
			if (withIcon)
				ReadIcon(title, probe);
			return probe;
		}
		const auto type = DetermineCafeSystemFileType(fs::path(path));
		if (type == CafeTitleFileType::RPX || type == CafeTitleFileType::ELF)
		{
			probe.format = "rpx";
			return probe;
		}
		if (title.GetFormat() == TitleInfo::TitleDataFormat::NUS)
		{
			// the ticket holds the title's key, itself locked with the console's common key
			if (!cemu::fs::exists(fs::path(path).parent_path() / "title.tik", ec))
				probe.error = "wiiu_no_ticket";
			else if (!EmuCoreD_ReadCommonKey(commonKey))
				probe.error = "wiiu_missing_common_key";
			else
				probe.error = "wiiu_bad_game_files";
		}
		else if (title.GetInvalidReason() == TitleInfo::InvalidReason::NO_DISC_KEY)
			probe.error = "wiiu_missing_disc_key";
		else if (title.GetFormat() == TitleInfo::TitleDataFormat::WUD && !EmuCoreD_ReadCommonKey(commonKey))
			probe.error = "wiiu_missing_common_key";
		else if (title.GetInvalidReason() == TitleInfo::InvalidReason::UNKNOWN_FORMAT)
			probe.error = cemu::fs::exists(fs::path(path), ec) ? "wiiu_unknown_format" : "wiiu_file_unreadable";
		else if (title.GetInvalidReason() == TitleInfo::InvalidReason::BAD_PATH_OR_INACCESSIBLE)
			probe.error = "wiiu_file_unreadable";
		else
			probe.error = "wiiu_bad_game_files";
		return probe;
	}
} // namespace emucored
