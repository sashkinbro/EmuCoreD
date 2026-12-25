// SPDX-License-Identifier: GPL-3.0-or-later
// The settings this core offers. The same table stands in WiiUOptions.kt; a test compares both.
#include "WiiUBridge.h"

#include "Cafe/GameProfile/GameProfile.h"
#include "audio/IAudioAPI.h"
#include "config/ActiveSettings.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "config/EcdConfig.h"

#include <charconv>

namespace emucored
{
	namespace
	{
		struct Option
		{
			const char* key;
			const char* initial;
			// values separated by commas; "a..b/step" is a range of numbers, "*" is free text
			const char* values;
			bool restart;
		};
		constexpr Option kOptions[] = {
			{"resolution", "1", "0.5,0.75,1,1.5,2,3,4,5,6,7,8,9,10", true},
			{"graphics_packs", "", "*", true},
			{"cheats", "", "*", false},
			{"aspect_ratio", "auto", "auto,stretch", false},
			{"main_screen", "tv", "tv,gamepad", false},
			{"upscale_filter", "linear", "linear,bicubic,hermite,nearest,fsr,sgsr,sgsr_edge", false},
			{"downscale_filter", "linear", "linear,bicubic,hermite,nearest", false},
			{"upscale_sharpness", "100", "0..100/10", false},
			{"vsync", "false", "true,false", false},
			{"async_shaders", "true", "true,false", false},
			{"accurate_barriers", "true", "true,false", false},
			{"gpu_sync", "auto", "auto,full,fast", true},
			{"accurate_shader_math", "auto", "auto,true,false", true},
			{"turnip_sysmem", "true", "true,false", true},
			{"custom_driver_path", "", "*", true},
			{"cpu_backend", "auto", "auto,multicore,singlecore,interpreter", true},
			{"thread_quantum", "auto", "auto,20000,45000,60000,80000,100000", true},
			{"power_saving", "false", "true,false", false},
			{"language", "english", "japanese,english,french,german,italian,spanish,chinese,korean,dutch,portuguese,russian,taiwanese", true},
			{"boot_sound", "false", "true,false", true},
			{"audio_enabled", "true", "true,false", false},
			{"volume", "100", "0..100/1", false},
			{"gamepad_volume", "50", "0..100/1", false},
			{"audio_latency", "24", "12,24,36,48,72,96", false},
			{"controller", "gamepad", "gamepad,pro,remote,sideways,nunchuk", false},
			{"other_controllers", "pro", "pro,remote,sideways,nunchuk", false},
			{"motion", "true", "true,false", false},
			{"motion_stick", "false", "true,false", false},
			{"rumble", "true", "true,false", false},
		};

		std::mutex s_mutex;
		std::unordered_map<std::string_view, std::string> s_values;
		// the core's configuration exists and options go straight into it
		bool s_configured = false;

		const Option* Find(std::string_view key)
		{
			for (const auto& option : kOptions)
				if (key == option.key)
					return &option;
			return nullptr;
		}
		int Number(std::string_view text)
		{
			int number = 0;
			std::from_chars(text.data(), text.data() + text.size(), number);
			return number;
		}
		std::vector<std::string> Values(const Option& option)
		{
			std::vector<std::string> values;
			const std::string_view text = option.values;
			if (const auto dots = text.find(".."); dots != std::string_view::npos)
			{
				const auto slash = text.find('/');
				for (int i = Number(text.substr(0, dots)); i <= Number(text.substr(dots + 2)); i += Number(text.substr(slash + 1)))
					values.push_back(std::to_string(i));
				return values;
			}
			for (size_t at = 0; at <= text.size();)
			{
				const auto end = std::min(text.find(',', at), text.size());
				values.emplace_back(text.substr(at, end - at));
				at = end + 1;
			}
			return values;
		}
		int Position(const Option& option, std::string_view value)
		{
			const auto values = Values(option);
			return static_cast<int>(std::find(values.begin(), values.end(), value) - values.begin());
		}
		const std::string Get(std::string_view key)
		{
			const auto it = s_values.find(key);
			return it != s_values.end() ? it->second : Find(key)->initial;
		}
		bool On(std::string_view key)
		{
			return Get(key) == "true";
		}

		// Everything that may change while the game runs. s_mutex is held.
		void ApplyLive()
		{
			auto& config = GetConfig();
			config.fullscreen_scaling = Get("aspect_ratio") == "stretch" ? kStretch : kKeepAspectRatio;
			config.upscale_filter = Position(*Find("upscale_filter"), Get("upscale_filter"));
			config.downscale_filter = Position(*Find("downscale_filter"), Get("downscale_filter"));
			config.upscale_sharpness = Number(Get("upscale_sharpness"));
			config.vsync = On("vsync") ? 1 : 0;
			config.async_compile = On("async_shaders");
			config.vk_accurate_barriers = On("accurate_barriers");
			config.save_battery = On("power_saving");
			config.audio_delay = Number(Get("audio_latency")) / 12;
			IAudioAPI::SetAudioDelay(static_cast<uint32>(config.audio_delay));
			const bool audio = On("audio_enabled");
			SetVolumes(audio ? Number(Get("volume")) : 0, audio ? Number(Get("gamepad_volume")) : 0);
			SetScreensSwapped(Get("main_screen") == "gamepad");
		}
	} // namespace

	std::vector<std::string> DescribeOptions()
	{
		std::vector<std::string> lines;
		for (const auto& option : kOptions)
		{
			std::string line = fmt::format("{}|{}|", option.key, option.initial);
			const auto values = Values(option);
			for (size_t i = 0; i < values.size(); i++)
				line += (i ? "," : "") + values[i];
			lines.push_back(line + (option.restart ? "|1" : "|0"));
		}
		return lines;
	}

	std::string OptionValue(std::string_view key)
	{
		std::scoped_lock lock(s_mutex);
		return Get(key);
	}

	OptionResult SetOption(const std::string& key, const std::string& value)
	{
		const auto* option = Find(key);
		if (!option)
			return OptionResult::Unknown;
		if (std::string_view(option->values) != "*")
		{
			const auto values = Values(*option);
			if (std::find(values.begin(), values.end(), value) == values.end())
				return OptionResult::Invalid;
		}
		bool configured;
		{
			std::scoped_lock lock(s_mutex);
			configured = s_configured;
			const bool changed = Get(key) != value;
			s_values[option->key] = value;
			if (!configured || !changed)
				return OptionResult::Applied;
			if (option->restart)
				return OptionResult::NextStart;
			ApplyLive();
		}
		if (key == "controller" || key == "other_controllers")
			SetControllers();
		if (key == "controller" || key == "motion")
			SetMotionEnabled(OptionValue("motion") == "true");
		if (key == "motion_stick")
			SetMotionStick(value == "true");
		if (key == "rumble")
			SetRumbleEnabled(value == "true");
		if (key == "cheats")
			ApplyCheats();
		return OptionResult::Applied;
	}

	void ApplyOptionsBeforeStart()
	{
		std::scoped_lock lock(s_mutex);
		auto& config = GetConfig();
		config.graphic_api = kVulkan;
		config.play_boot_sound = On("boot_sound");
		config.console_language = static_cast<CafeConsoleLanguage>(Position(*Find("language"), Get("language")));
		config.custom_driver_path = Get("custom_driver_path");
		config.audio_api = IAudioAPI::Cubeb;
		config.tv_device = L"default";
		config.pad_device = L"default";
		config.tv_channels = config.pad_channels = kStereo;
		config.input_device.clear();
		config.portal_device.clear();
		// not part of this version, whatever a settings.xml on disk says
		config.frame_gen.enabled = false;
		config.perf_log = PerfLog::Tunable("perf_full", 0) != 0; // GPU times for measurements
		config.overlay.position = ScreenPosition::kDisabled;
		config.notification.position = ScreenPosition::kDisabled;
		config.account.legacy_online_enabled = false;
		config.account.service_select.clear();
		config.account.service_select[ActiveSettings::GetPersistentId()] = NetworkService::Offline;
		ApplyLive();
		s_configured = true;
	}

	void ApplyOptionsToProfile(GameProfile& profile)
	{
		std::scoped_lock lock(s_mutex);
		const auto cpu = Get("cpu_backend");
		if (cpu == "multicore")
			profile.SetCPUMode(CPUMode::MulticoreRecompiler);
		else if (cpu == "singlecore")
			profile.SetCPUMode(CPUMode::SinglecoreRecompiler);
		else if (cpu == "interpreter")
			profile.SetCPUMode(CPUMode::SinglecoreInterpreter);
		if (const auto quantum = Get("thread_quantum"); quantum != "auto")
			profile.SetThreadQuantum(static_cast<uint32>(Number(quantum)));
		if (const auto math = Get("accurate_shader_math"); math != "auto")
			profile.SetAccurateShaderMul(math == "true" ? AccurateShaderMulOption::Everywhere : AccurateShaderMulOption::False);
		if (const auto sync = Get("gpu_sync"); sync != "auto")
			profile.SetFullSyncAtGX2DrawDone(sync == "full");
	}
} // namespace emucored
