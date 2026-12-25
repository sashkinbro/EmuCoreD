// SPDX-License-Identifier: GPL-3.0-or-later
// Shared parts of the bridge between the Wii U core and WiiUNative.kt. All of it lives in the ":wiiu" process.
#pragma once

#include <jni.h>
#include <android/native_window.h>

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class GameProfile;

// Set while the game stands still; the patched LatteTiming.cpp reads it.
extern std::atomic_bool g_emucoredPaused;
// Added to PPCTimer.cpp by Runtime.cmake.
void EmuCoreD_FreezeGuestClock(bool frozen);

namespace emucored
{
	// Keep in step with WiiUEvent in WiiUNative.kt.
	enum class Event : int
	{
		Rumble = 1,		 // a: player, b: strength 0..255
		KeyboardShow = 2, // a: longest text (0: no limit), text: what the field holds
		KeyboardHide = 3,
		GameExited = 4,	 // a: the title's return status
		CoreMessage = 5, // text: what the core would show in a message box
		PackApplied = 6, // a: 1 applied, 0 no matching pack on disk; text: pack and preset
		DriverFallback = 7, // the custom driver did not load, the system's is used
		CheatsNotForThisVersion = 8, // a: how many cheats found nothing to change in this version of the game
	};

	// ---- WiiUEvents.cpp ----
	bool InitJava(JavaVM* vm, JNIEnv* env);
	// Safe from any thread and from the core's fibers: the call into Java happens on another thread.
	void PostEvent(Event type, int a = 0, int b = 0, std::string text = {});
	// Waits until the events posted so far have been handed over.
	bool FlushEvents(int timeoutMs);
	// Runs the call on a Java thread and waits for it. For the file callbacks, which come from fibers.
	void CallJava(const std::function<void(JNIEnv*, jclass)>& call);
	std::string FromJava(JNIEnv* env, jstring text);
	jstring ToJava(JNIEnv* env, std::string_view utf8);

	// ---- WiiUFiles.cpp ----
	void InstallFileCallbacks();

	// ---- WiiUOptions.cpp ----
	enum class OptionResult : int
	{
		Applied = 0,
		Unknown = 1,
		Invalid = 2,
		NextStart = 3, // accepted, takes effect with the next start
	};
	OptionResult SetOption(const std::string& key, const std::string& value);
	std::string OptionValue(std::string_view key);
	// "key|default|value,value|0 or 1 (restart)" for every option: the Kotlin table is tested against this list.
	std::vector<std::string> DescribeOptions();
	// Writes everything into the core's configuration; the core has just loaded its own file.
	void ApplyOptionsBeforeStart();
	void ApplyOptionsToProfile(GameProfile& profile);

	// ---- WiiUPacks.cpp ----
	// Sets the resolution and turns on the graphic packs chosen by the option "graphics_packs".
	void ApplyGraphicPacks(uint64_t titleId);
	// Puts the cheats of the option "cheats" in place of the present ones, on a thread of its own. The game may run.
	void ApplyCheats();

	// ---- WiiUInput.cpp ----
	constexpr int kPlayers = 4;
	void InitInput();
	void SetControllers();
	// buttons: one bit per EmulatedController button of WiiUPad in Kotlin; sticks -1..1, up is positive.
	void SetPad(int player, uint32_t buttons, float lx, float ly, float rx, float ry);
	// x and y 0..1 on the GamePad's screen.
	void SetTouch(float x, float y, bool down);
	void SetMotion(int64_t timeNs, const float gyro[3], const float accel[3]);
	void SetMotionEnabled(bool enabled);
	void SetMotionStick(bool enabled); // the right stick turns the GamePad
	void SetRumbleEnabled(bool enabled);
	void ResetInput();

	// ---- WiiUProbe.cpp ----
	struct Probe
	{
		std::string error; // empty when the title can be started
		uint64_t titleId = 0;
		std::string name;
		std::string region;
		std::string format;
		uint32_t version = 0;
		int iconWidth = 0, iconHeight = 0;
		std::vector<int32_t> icon; // ARGB
	};
	Probe ProbeTitle(const std::string& path, bool withIcon);
	// Virtual file system and keys, all that a look into a file needs. Fine to call again.
	void InitFiles();

	// ---- WiiURuntime.cpp ----
	struct Folders
	{
		std::string user, data, nativeLibraries, internal;
	};
	// Once per process, before anything else.
	void SetFolders(const Folders& folders);
	// Empty when the game runs, otherwise an error code. Blocks; call once per process.
	std::string StartGame(const std::string& path, const std::vector<std::string>& extraTitles, bool paused);
	void SetPaused(bool paused);
	// The answers of EmuCoreD_QuickSave. A paused game stays paused.
	std::string QuickState(const std::string& path, bool load);
	// Ends the game and writes its files. The process ends afterwards.
	bool StopGame();
	bool GameRunning();
	// Both take over the caller's reference. Null takes the window away; the old one is free when the call returns.
	void SetTvWindow(ANativeWindow* window, int width, int height);
	void SetTvSize(int width, int height);
	void SetGamePadWindow(ANativeWindow* window, int width, int height);
	void SetGamePadSize(int width, int height);
	void SetScreensSwapped(bool swapped);
	void SetVolumes(int tv, int gamePad);
	bool SetSpeed(float speed);
	void KeyboardText(const std::u16string& text);
	void KeyboardDone();
	void KeyboardCancel(); // the same as done for a game that has no cancel button

	struct Stats
	{
		uint32_t frames = 0;
		double fps = 0;
		int tvWidth = 0, tvHeight = 0; // the size in which the game's TV picture is drawn, 0: none yet
	};
	Stats ReadStats();
} // namespace emucored
