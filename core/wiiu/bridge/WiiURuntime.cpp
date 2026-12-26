// SPDX-License-Identifier: MPL-2.0
// The life of one game. The order of the start steps follows NativeEmulation.cpp of the Android
// ports (MPL-2.0).
#include "WiiUBridge.h"
#include "GuestThreads.h"
#include "QuickSave.h"
#include "ShaderFixes.h"

#include "Cafe/HW/Espresso/Recompiler/PPCRecompilerAhead.h"
#include "Cafe/CafeSystem.h"
#include "Cafe/GameProfile/GameProfile.h"
#include "Cafe/HW/Latte/Core/Latte.h"
#include "Cafe/HW/Latte/Core/LatteOverlay.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"
#include "Cafe/OS/libs/coreinit/coreinit_Thread.h"
#include "Cafe/OS/libs/swkbd/swkbd.h"
#include "Cafe/TitleList/TitleList.h"
#include "Ecd/ncrypto/ncrypto.h"
#include "WindowSystem.h"
#include "audio/AudioOutput.h"
#include "config/ActiveSettings.h"
#include "config/NetworkSettings.h"

#include <media/NdkImageReader.h>

void EcdCommonInit(); // main.cpp
extern std::atomic<void*> g_emucoredTvWindow; // VulkanRenderer.cpp as changed by Runtime.cmake
extern std::atomic_bool g_emucoredPadChanged;
extern std::atomic_bool g_emucoredRedraw; // a paused game shows its last picture again

std::atomic_bool g_emucoredPaused = false;

void EmuCoreD_ShowCoreMessage(std::string_view message)
{
	// the core may end the process right after this, so the text has to be out first
	emucored::PostEvent(emucored::Event::CoreMessage, 0, 0, std::string(message));
	emucored::FlushEvents(1000);
}

namespace emucored
{
	namespace
	{
		std::atomic_bool s_running = false;

		// ---- Windows ----
		std::mutex s_windowMutex;
		bool s_rendererReady = false;
		ANativeWindow* s_tvWindow = nullptr;  // the app's, with our reference; null while there is none
		ANativeWindow* s_padWindow = nullptr;

		// Stands in for the TV window while the app has none: the core cannot run without a window. Its pictures are
		// thrown away.
		struct Placeholder
		{
			static constexpr int kWidth = 320, kHeight = 180;
			AImageReader* reader = nullptr;
			ANativeWindow* window = nullptr;
			Placeholder()
			{
				if (AImageReader_newWithUsage(kWidth, kHeight, AIMAGE_FORMAT_RGBA_8888, AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE, 3, &reader) != AMEDIA_OK)
					return;
				AImageReader_ImageListener listener{nullptr, [](void*, AImageReader* source) {
					AImage* image = nullptr;
					if (AImageReader_acquireLatestImage(source, &image) == AMEDIA_OK)
						AImage_delete(image);
				}};
				AImageReader_setImageListener(reader, &listener);
				AImageReader_getWindow(reader, &window);
			}
		};
		ANativeWindow* PlaceholderWindow()
		{
			static Placeholder placeholder;
			return placeholder.window;
		}

		void ShowTvOn(ANativeWindow* window, int width, int height)
		{
			auto& info = WindowSystem::GetWindowInfo();
			info.width = info.phys_width = window ? width : Placeholder::kWidth;
			info.height = info.phys_height = window ? height : Placeholder::kHeight;
			info.canvas_main.surface = window ? window : PlaceholderWindow();
			info.canvas_main.surface.notify_all();
			g_emucoredRedraw = true;
		}

		// The caller holds s_windowMutex. Throws when no swapchain can be made.
		void ConnectWindows()
		{
			int width, height;
			WindowSystem::GetWindowPhysSize(width, height);
			VulkanRenderer::GetInstance()->InitializeSurface({width, height}, true);
			g_emucoredPadChanged = WindowSystem::GetWindowInfo().canvas_pad.surface.load() != nullptr;
			s_rendererReady = true;
		}

		// Until the GPU thread has let go of a window that is about to disappear.
		template<typename Condition>
		void WaitForGpu(Condition done)
		{
			for (int i = 0; i < 250 && s_running && !done(); i++)
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}

		// ---- Pause ----
		std::mutex s_pauseMutex;
		bool s_pauseWanted = false, s_pauseApplied = false;
		std::atomic_bool s_stopping = false;
		std::chrono::steady_clock::time_point s_startTime; // set before s_running

		void PlayAudio(bool play)
		{
			std::shared_lock lock(g_audioMutex);
			for (auto* device : {&g_tvAudio, &g_padAudio})
				if (*device)
					play ? (*device)->Play() : (*device)->Stop();
		}

		void ApplyPause()
		{
			std::scoped_lock lock(s_pauseMutex);
			// before the game's first thread exists there is nothing to hold
			if (s_pauseWanted == s_pauseApplied || s_stopping || !g_isGPUInitFinished || activeThreadCount == 0)
				return;
			if (s_pauseWanted)
			{
				g_emucoredPaused = true;
				CafeSystem::PauseTitle();
				EmuCoreD_FreezeGuestClock(true);
				PlayAudio(false);
				PPCRecompilerAhead::Save();
			}
			else
			{
				PlayAudio(true);
				EmuCoreD_FreezeGuestClock(false);
				CafeSystem::ResumeTitle();
				g_emucoredPaused = false;
			}
			s_pauseApplied = s_pauseWanted;
		}

		// ---- System ----
		class System : public CafeSystem::SystemImplementation
		{
		  public:
			// A game that starts another one, or itself again, takes the renderer down with it.
			void CafeRecreateCanvas() override
			{
				std::scoped_lock lock(s_windowMutex);
				if (g_renderer)
					return;
				try
				{
					g_renderer = std::make_unique<VulkanRenderer>();
					ConnectWindows();
				}
				catch (const std::exception& ex)
				{
					EmuCoreD_ShowCoreMessage(ex.what());
				}
			}
			void CafePPCProcessExit() override
			{
				PostEvent(Event::GameExited, CafeSystem::GetForegroundTitleReturnStatus().value_or(0));
			}
		};

		void CreateConsoleFolders()
		{
			std::error_code ec;
			const auto mlc = ActiveSettings::GetMlcPath();
			for (const char* folder : {"sys", "usr/title/00050000", "usr/title/0005000c", "usr/title/0005000e",
					 "usr/save/00050010/1004a000/user/common/db", "usr/save/00050010/1004a100/user/common/db",
					 "usr/save/00050010/1004a200/user/common/db", "sys/title/0005001b/1005c000/content",
					 "sys/title/0005001b/10056000/content"})
				fs::create_directories(mlc / folder, ec);
			fs::create_directories(ActiveSettings::GetConfigPath("controllerProfiles"), ec);
			fs::create_directories(ActiveSettings::GetUserDataPath("graphicPacks"), ec);
			// lists that some games read from the console's system files
			const auto system = mlc / "sys/title/0005001b/1005c000/content";
			if (!fs::exists(system / "language.txt", ec))
			{
				std::ofstream file(system / "language.txt");
				for (const char* language : {"ja", "en", "fr", "de", "it", "es", "ko", "nl", "pt", "ru", "zh"})
					file << '"' << language << "\",\n";
			}
			if (!fs::exists(system / "country.txt", ec))
			{
				std::ofstream file(system / "country.txt");
				for (int i = 0; i < 201; i++)
				{
					const std::string_view country = NCrypto::GetCountryAsString(i);
					if (country == "NN")
						file << "NULL,\n";
					else
						file << '"' << country << "\",\n";
				}
			}
			// The console keeps the shapes of the Mii faces there. Without them the Mii library of a game does not start, and
			// some games (Minecraft) then stop at once. These hold only the header, with no shapes: such a Mii stays invisible.
			const auto faces = mlc / "sys/title/0005001b/10056000/content";
			for (const char* name : {"FFLResMiddle.dat", "FFLResHigh.dat"})
			{
				if (fs::exists(faces / name, ec))
					continue;
				std::array<char, 0x8000> empty{'F', 'F', 'R', 'A', 0, 7, 0, 0};
				std::ofstream(faces / name, std::ios::binary).write(empty.data(), empty.size());
			}
		}

		// ---- Keyboard ----
		std::mutex s_keyboardMutex;
		bool s_keyboardOpen = false;
		size_t s_keyboardLength = 0;

		class Keyboard : public swkbd::swkbdCallbacks
		{
			void showSoftwareKeyboard(const std::string& initialText, sint32 maxLength) override
			{
				{
					std::scoped_lock lock(s_keyboardMutex);
					s_keyboardOpen = true;
					s_keyboardLength = initialText.size();
				}
				PostEvent(Event::KeyboardShow, std::max(maxLength, 0), 0, initialText);
			}
			void hideSoftwareKeyboard() override
			{
				{
					std::scoped_lock lock(s_keyboardMutex);
					s_keyboardOpen = false;
				}
				PostEvent(Event::KeyboardHide);
			}
		};

		std::string Prepare(const std::string& path, const std::vector<std::string>& extraTitles, const Probe& probe)
		{
			using CafeSystem::PREPARE_STATUS_CODE;
			for (const auto& extra : extraTitles)
				CafeTitleList::AddTitleFromPath(fs::path(extra)); // updates and add-ons outside the console's storage
			if (probe.format == "rpx")
				return CafeSystem::PrepareForegroundTitleFromStandaloneRPX(fs::path(path)) == PREPARE_STATUS_CODE::SUCCESS ? "" : "wiiu_bad_game_files";
			CafeTitleList::AddTitleFromPath(fs::path(path));
			TitleId base = 0;
			CafeTitleList::FindBaseTitleId(probe.titleId, base);
			const auto status = CafeSystem::PrepareForegroundTitle(base);
			if (status == PREPARE_STATUS_CODE::SUCCESS)
				return {};
			// an update or add-on was opened and the game it belongs to is not here
			return base != probe.titleId ? "wiiu_base_files_missing" : "wiiu_bad_game_files";
		}

		std::string Start(const std::string& path, const std::vector<std::string>& extraTitles)
		{
			// a bad file is told apart before the slow part
			const auto probe = ProbeTitle(path, false);
			if (!probe.error.empty())
				return probe.error;
			if (!PlaceholderWindow())
				return "wiiu_initialization_failed";

			GetConfigHandle().SetFilename(ActiveSettings::GetConfigPath("settings.xml").generic_wstring());
			CreateConsoleFolders();
			NetworkConfig::LoadOnce();
			ActiveSettings::Init();
			LatteOverlay_init();
			EcdCommonInit();
			// log_flags=<sum of 2^LogType> in tuning.txt: which calls of the game go to the log
			if (const auto flags = PerfLog::Tunable("log_flags", 0))
				ecdLog_setActiveLoggingFlags(static_cast<uint64>(flags));
			ApplyOptionsBeforeStart();
			static System system;
			CafeSystem::SetImplementation(&system);
			static const auto keyboard = std::make_shared<Keyboard>();
			swkbd::setSwkbdCallbacks(keyboard);

			// the driver is loaded before the game's own profile would be: read it once ahead
			if (probe.titleId)
				g_current_game_profile->Load(probe.titleId);
			if (OptionValue("turnip_sysmem") == "false")
				g_current_game_profile->SetTurnipSysmem(false);
			std::error_code ec;
			const auto driverFailed = ActiveSettings::GetInternalPath("custom_driver_failed");
			fs::remove(driverFailed, ec);
			if (!InitializeGlobalVulkan())
				return "wiiu_vulkan_unavailable";
			if (fs::exists(driverFailed, ec))
				PostEvent(Event::DriverFallback);

			try
			{
				std::scoped_lock lock(s_windowMutex);
				auto& info = WindowSystem::GetWindowInfo();
				info.app_active = true;
				info.dpi_scale = info.pad_dpi_scale = 2.0;
				info.window_main.surface = PlaceholderWindow();
				if (!info.canvas_main.surface.load())
					ShowTvOn(nullptr, 0, 0);
				g_renderer = std::make_unique<VulkanRenderer>();
				ConnectWindows();
			}
			catch (const std::exception& ex)
			{
				PostEvent(Event::CoreMessage, 0, 0, ex.what());
				return "wiiu_vulkan_unsupported";
			}

			InitInput();
			if (auto error = Prepare(path, extraTitles, probe); !error.empty())
				return error;
			ApplyOptionsToProfile(*g_current_game_profile);
			ppcThreadQuantum = g_current_game_profile->GetThreadQuantum();
			ApplyGraphicPacks(CafeSystem::GetForegroundTitleId());
			ChooseShaderFixes(CafeSystem::GetForegroundTitleId(), CafeSystem::GetForegroundTitleName());
			CafeSystem::LaunchForegroundTitle();
			return {};
		}
	} // namespace

	void SetFolders(const Folders& folders)
	{
		static std::once_flag once;
		std::call_once(once, [&] {
			const fs::path user(folders.user), internal(folders.internal);
			std::set<fs::path> failed;
			ActiveSettings::SetPaths(false, user / "emucored", user, user / "config", user / "cache", fs::path(folders.data), failed);
			ActiveSettings::SetNativeLibPath(folders.nativeLibraries);
			std::error_code ec;
			fs::create_directories(internal, ec);
			ActiveSettings::SetInternalDir(internal);
			InstallFileCallbacks();
		});
	}

	std::string StartGame(const std::string& path, const std::vector<std::string>& extraTitles, bool paused)
	{
		static std::atomic_bool used = false;
		if (used.exchange(true))
			return "wiiu_session_busy"; // the core keeps too much state for a second game in one process
		{
			std::scoped_lock lock(s_pauseMutex);
			s_pauseWanted = paused;
		}
		std::string error;
		try
		{
			error = Start(path, extraTitles);
		}
		catch (const std::exception& ex)
		{
			PostEvent(Event::CoreMessage, 0, 0, ex.what());
			error = "wiiu_initialization_failed";
		}
		if (!error.empty())
			return error;
		s_startTime = std::chrono::steady_clock::now();
		s_running = true;
		std::thread([] {
			while (!s_stopping)
			{
				ApplyPause();
				std::this_thread::sleep_for(std::chrono::milliseconds(20));
			}
		}).detach();
		return {};
	}

	void SetPaused(bool paused)
	{
		{
			std::scoped_lock lock(s_pauseMutex);
			s_pauseWanted = paused;
		}
		if (s_running)
			ApplyPause();
	}

	static std::string TryQuickState(const std::string& path, bool load, bool& paused)
	{
		std::scoped_lock lock(s_pauseMutex); // nobody pauses, resumes or ends the game meanwhile
		paused = s_pauseApplied;
		if (!s_running || s_stopping)
			return "busy";
		if (!g_isGPUInitFinished || activeThreadCount == 0)
			return "not_ready";
		coreinit::EmuCoreD_HoldGuestThreads(true);
		if (s_pauseApplied)
		{
			// held, but not suspended: whoever is inside a system function comes to its end
			EmuCoreD_FreezeGuestClock(false);
			CafeSystem::ResumeTitle();
		}
		std::string error = EmuCoreD_QuickSave(path, load);
		if (s_pauseApplied)
		{
			CafeSystem::PauseTitle();
			EmuCoreD_FreezeGuestClock(true);
			g_emucoredRedraw = true;
		}
		coreinit::EmuCoreD_HoldGuestThreads(false);
		return error;
	}

	std::string QuickState(const std::string& path, bool load)
	{
		// a game that has just been started loads its modules and reads its files first
		const auto until = s_startTime + std::chrono::seconds(60);
		while (true)
		{
			bool paused = false;
			std::string error = TryQuickState(path, load, paused);
			if (!load || (error != "not_ready" && error != "busy") || paused || !s_running || s_stopping || std::chrono::steady_clock::now() > until)
				return error;
			std::this_thread::sleep_for(std::chrono::milliseconds(300));
		}
	}

	bool StopGame()
	{
		if (s_stopping.exchange(true) || !s_running)
			return false;
		SetTvWindow(nullptr, 0, 0); // never wait for a picture nobody can take
		{
			// the game's threads stay held, only waits on its clock must end
			std::scoped_lock lock(s_pauseMutex);
			EmuCoreD_FreezeGuestClock(false);
			g_emucoredPaused = false;
		}
		CafeSystem::ShutdownTitle();
		s_running = false;
		return true;
	}

	bool GameRunning()
	{
		return s_running && !s_stopping;
	}

	void SetTvWindow(ANativeWindow* window, int width, int height)
	{
		std::scoped_lock lock(s_windowMutex);
		if (window && window == s_tvWindow)
		{
			ShowTvOn(window, width, height); // new size only
			ANativeWindow_release(window);
			return;
		}
		auto* old = std::exchange(s_tvWindow, window);
		ShowTvOn(window, width, height);
		if (!old)
			return;
		if (s_rendererReady)
			WaitForGpu([] { return g_emucoredTvWindow.load() == WindowSystem::GetWindowInfo().canvas_main.surface.load(); });
		ANativeWindow_release(old); // Vulkan holds its own reference as long as it needs one
	}

	void SetTvSize(int width, int height)
	{
		std::scoped_lock lock(s_windowMutex);
		if (s_tvWindow)
			ShowTvOn(s_tvWindow, width, height);
	}

	void SetGamePadWindow(ANativeWindow* window, int width, int height)
	{
		std::scoped_lock lock(s_windowMutex);
		auto& info = WindowSystem::GetWindowInfo();
		auto* old = std::exchange(s_padWindow, window);
		info.pad_width = info.phys_pad_width = width;
		info.pad_height = info.phys_pad_height = height;
		info.canvas_pad.surface = window;
		info.pad_open = window != nullptr;
		if (s_rendererReady)
		{
			g_emucoredPadChanged = true;
			WaitForGpu([] { return !g_emucoredPadChanged.load(); });
		}
		g_emucoredRedraw = true;
		if (old)
			ANativeWindow_release(old);
	}

	void SetGamePadSize(int width, int height)
	{
		std::scoped_lock lock(s_windowMutex);
		auto& info = WindowSystem::GetWindowInfo();
		info.pad_width = info.phys_pad_width = width;
		info.pad_height = info.phys_pad_height = height;
		g_emucoredRedraw = true;
	}

	void SetScreensSwapped(bool swapped)
	{
		auto& info = WindowSystem::GetWindowInfo();
		// the core shows the GamePad's picture on the main window while TAB is held
		info.set_keystate(static_cast<uint32>(WindowSystem::PlatformKeyCodes::TAB), swapped);
		info.swap_screens = swapped;
		g_emucoredRedraw = true;
	}

	void SetVolumes(int tv, int gamePad)
	{
		auto& config = GetConfig();
		config.tv_volume = tv;
		config.pad_volume = gamePad;
		std::shared_lock lock(g_audioMutex);
		g_padVolume = gamePad;
		if (g_tvAudio)
			g_tvAudio->SetVolume(tv);
		if (g_padAudio)
			g_padAudio->SetVolume(gamePad);
	}

	bool SetSpeed(float speed)
	{
		const int shift = speed == 1.0f ? 3 : speed == 2.0f ? 2 : speed == 4.0f ? 1 : speed == 0.5f ? 4 : -1;
		if (shift < 0)
			return false;
		ActiveSettings::SetTimerShiftFactor(static_cast<uint8>(shift));
		return true;
	}

	void KeyboardText(const std::u16string& text)
	{
		std::scoped_lock lock(s_keyboardMutex);
		if (!s_keyboardOpen || !GameRunning())
			return;
		for (; s_keyboardLength > 0; s_keyboardLength--)
			swkbd::keyInput(swkbd::BACKSPACE_KEYCODE);
		for (const char16_t c : text)
			if (c >= swkbd::CONTROL_KEYCODE && c != swkbd::BACKWARDS_DELETE_KEYCODE)
			{
				swkbd::keyInput(c);
				s_keyboardLength++;
			}
	}

	void KeyboardDone()
	{
		{
			std::scoped_lock lock(s_keyboardMutex);
			if (!s_keyboardOpen || !GameRunning())
				return;
		}
		swkbd::keyInput(swkbd::RETURN_KEYCODE); // comes back through hideSoftwareKeyboard
	}

	void KeyboardCancel()
	{
		{
			std::scoped_lock lock(s_keyboardMutex);
			if (!s_keyboardOpen || !GameRunning())
				return;
		}
		swkbd::keyInput(swkbd::canCancel() ? swkbd::CANCEL_KEYCODE : swkbd::RETURN_KEYCODE);
	}

	Stats ReadStats()
	{
		Stats stats;
		if (!GameRunning())
			return stats;
		stats.frames = LatteGPUState.frameCounter;
		stats.fps = LatteOverlay_GetFps();
		const uint64 picture = g_emucoredTvPicture;
		stats.tvWidth = static_cast<int>(picture >> 32);
		stats.tvHeight = static_cast<int>(picture & 0xFFFFFFFF);
		return stats;
	}
} // namespace emucored
