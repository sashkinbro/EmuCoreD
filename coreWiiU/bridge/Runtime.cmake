# SPDX-License-Identifier: GPL-3.0-or-later
set(BRIDGE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(CORE_SRC "${CMAKE_SOURCE_DIR}/src")
include("${BRIDGE_DIR}/../../core-common/diagnostics.cmake")
# The port's own app library and its Java glue are not ours: never build them, not even with "all".
set_property(TARGET CemuAndroid PROPERTY EXCLUDE_FROM_ALL TRUE)

# Reads a source of the core into <variable>; the build is configured again when that source changes.
function(emucored_wiiu_read variable path)
    set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CORE_SRC}/${path}")
    file(READ "${CORE_SRC}/${path}" content)
    string(REPLACE "\r\n" "\n" content "${content}")
    set(${variable} "${content}" PARENT_SCOPE)
endfunction()
# Builds the changed copy instead of the original one. Includes next to the original still resolve.
function(emucored_wiiu_use target path content)
    set(generated "${CMAKE_BINARY_DIR}/emucored/${path}")
    set(old "")
    if(EXISTS "${generated}")
        file(READ "${generated}" old)
    endif()
    if(NOT old STREQUAL content)
        file(WRITE "${generated}" "${content}")
    endif()
    if(target)
        emucored_use_source(${target} "${CORE_SRC}/${path}" "${generated}")
        get_filename_component(folder "${CORE_SRC}/${path}" DIRECTORY)
        set_property(SOURCE "${generated}" TARGET_DIRECTORY ${target} APPEND PROPERTY INCLUDE_DIRECTORIES "${folder}")
    endif()
endfunction()
# Replaces the bytes of the array declared as <declaration> with zeros.
function(emucored_wiiu_blank variable declaration)
    string(FIND "${${variable}}" "${declaration}" start)
    if(start EQUAL -1)
        message(FATAL_ERROR "The array ${declaration} is no longer in the pinned core")
    endif()
    string(SUBSTRING "${${variable}}" ${start} -1 tail)
    string(FIND "${tail}" "}" length)
    string(SUBSTRING "${tail}" 0 ${length} before)
    string(REGEX REPLACE "0x[0-9A-Fa-f][0-9A-Fa-f]" "0x00" after "${before}")
    if(before STREQUAL after)
        message(FATAL_ERROR "The array ${declaration} holds no bytes")
    endif()
    string(REPLACE "${before}" "${after}" changed "${${variable}}")
    set(${variable} "${changed}" PARENT_SCOPE)
endfunction()

# --- No console keys in our library -----------------------------------------------------------------------
# The upstream sources contain console keys. We ship none: the key that opens installed titles with a ticket
# (NUS format) is read from the user's own otp.bin, the rest belongs to amiibo and online services, which this
# version does not offer.
emucored_wiiu_read(source Cemu/ncrypto/ncrypto.cpp)
emucored_wiiu_blank(source "uint8 commonKey[16] = {")
emucored_replace_checked(source "\n\t\tAES128_CBC_decrypt(key.b, m_encryptedTitleKey, 16, commonKey, iv);"
    "\n\t\t// the console's common key, from the user's own dump\n\t\tif (std::ifstream otp(ActiveSettings::GetUserDataPath(\"otp.bin\"), std::ios::binary); otp && otp.seekg(0xE0))\n\t\t\totp.read((char*)commonKey, sizeof(commonKey));\n\t\tAES128_CBC_decrypt(key.b, m_encryptedTitleKey, 16, commonKey, iv);")
emucored_wiiu_use(CemuComponents Cemu/ncrypto/ncrypto.cpp "#include <fstream>\n#include \"config/ActiveSettings.h\"\n${source}")
emucored_wiiu_read(source Cemu/napi/napi_idbe.cpp)
emucored_wiiu_blank(source "static uint8 idbeAesKeys[4 * 16] =")
emucored_wiiu_blank(source "static uint8 idbeAesIv[16] =")
emucored_wiiu_use(CemuComponents Cemu/napi/napi_idbe.cpp "${source}")
emucored_wiiu_read(source Cemu/napi/napi_act.cpp)
emucored_replace_checked(source "a2efa818a34fa16b8afbc8a74eba3eda" "")
emucored_replace_checked(source "c91cdb5658bd4954ade78533a339cf9a" "")
emucored_wiiu_use(CemuComponents Cemu/napi/napi_act.cpp "${source}")
emucored_wiiu_read(source Cafe/OS/libs/nn_idbe/nn_idbe.cpp)
emucored_wiiu_blank(source "static uint8 idbeAesKeys[4 * 16] =")
emucored_wiiu_blank(source "static uint8 idbeAesIv[16] =")
emucored_wiiu_use(CemuCafe Cafe/OS/libs/nn_idbe/nn_idbe.cpp "${source}")
emucored_wiiu_read(source Cafe/IOSU/nn/boss/boss_service.cpp)
emucored_wiiu_blank(source "uint8 bossAesKey[16] = {")
emucored_wiiu_use(CemuCafe Cafe/IOSU/nn/boss/boss_service.cpp "${source}")
emucored_wiiu_read(source Cafe/OS/libs/nn_nfp/AmiiboCrypto.h)
foreach(name dataKey_hmacKey dataKey_xorPad tagKey_hmacKey tagKey_xorPad)
    if(name MATCHES "xorPad")
        emucored_wiiu_blank(source "uint8 ${name}[32] = {")
    else()
        emucored_wiiu_blank(source "uint8 ${name}[16] = {")
    endif()
endforeach()
emucored_wiiu_blank(source "uint8 dataKey_magicBytes[14] = {")
emucored_wiiu_blank(source "uint8 tagKey_magicBytes[16] = {")
emucored_wiiu_use("" Cafe/OS/libs/nn_nfp/AmiiboCrypto.h "${source}")
emucored_wiiu_read(source Cafe/OS/libs/nn_nfp/nn_nfp.cpp)
emucored_wiiu_use(CemuCafe Cafe/OS/libs/nn_nfp/nn_nfp.cpp "${source}")
emucored_wiiu_read(source Cafe/IOSU/ccr_nfc/iosu_ccr_nfc.cpp)
foreach(name sNfcKey sNfcKeyIV sUnfixedInfosMagicBytes sLockedSecretMagicBytes sLockedSecretHmacKey sUnfixedInfosHmacKey)
    emucored_wiiu_blank(source "constexpr uint8 ${name}[] = {")
endforeach()
emucored_wiiu_use(CemuCafe Cafe/IOSU/ccr_nfc/iosu_ccr_nfc.cpp "${source}")
# Nor the sample line in a fresh keys.txt.
emucored_wiiu_read(source Cafe/Filesystem/FST/KeyCache.cpp)
emucored_replace_checked(source "\t\t\tfs_keys->writeString(\"541b9889519b27d363cd21604b97c67a # example key (can be deleted)\\r\\n\");\n" "")
emucored_wiiu_use(CemuCafe Cafe/Filesystem/FST/KeyCache.cpp "${source}")

# --- A paused game stands still ---------------------------------------------------------------------------
# Upstream suspends the game's threads but its clock runs on, so a game comes back to a jump in time. Here the
# clock stops with the threads and goes on from the same tick.
emucored_wiiu_read(source Cafe/HW/Espresso/PPCTimer.cpp)
emucored_replace_checked(source "\tsTimerSpinlock.lock();\n\t_mm_mfence();\n"
    "\tsTimerSpinlock.lock();\n\tif (s_emucoredFrozen) [[unlikely]]\n\t{\n\t\tconst uint64 frozen = _tickSummary;\n\t\tsTimerSpinlock.unlock();\n\t\treturn frozen;\n\t}\n\t_mm_mfence();\n")
emucored_replace_checked(source "// thread safe\nuint64 PPCTimer_getFromRDTSC()"
    "static bool s_emucoredFrozen = false; // guarded by sTimerSpinlock\n\n// thread safe\nuint64 PPCTimer_getFromRDTSC()")
emucored_wiiu_use(CemuCafe Cafe/HW/Espresso/PPCTimer.cpp "${source}
void EmuCoreD_FreezeGuestClock(bool frozen)
{
	if (frozen)
		PPCTimer_getFromRDTSC(); // take the time up to this moment
	sTimerSpinlock.lock();
	if (s_emucoredFrozen && !frozen)
		_rdtscLastMeasure = __rdtsc(); // the pause does not count
	s_emucoredFrozen = frozen;
	sTimerSpinlock.unlock();
}
")
# No screen refresh is announced to a paused game either.
emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteTiming.cpp)
emucored_replace_checked(source "void LatteTiming_signalVsync()\n{\n"
    "extern std::atomic_bool g_emucoredPaused;\nvoid LatteTiming_signalVsync()\n{\n\tif (g_emucoredPaused.load(std::memory_order_relaxed))\n\t\treturn;\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteTiming.cpp "${source}")

# --- The windows may change during play -------------------------------------------------------------------
# Upstream looks for a new TV window only after the old one was reported lost, gives up for good when a swapchain
# cannot be made, and builds the GamePad's swapchain on the caller's thread while the GPU thread uses it. Here the GPU
# thread takes over new windows by itself, also while the game is paused, and lets go of the old one first: Android
# does not let two surfaces use one window.
emucored_wiiu_read(source Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.cpp)
emucored_replace_checked(source "\tVkSurfaceKHR surface = CreateAndroidSurface(instance, window);\n"
    "\tVkSurfaceKHR surface = CreateAndroidSurface(instance, window);\n\tif (&windowInfo == &WindowSystem::GetWindowInfo().canvas_main)\n\t\tg_emucoredTvWindow = window;\n")
emucored_replace_checked(source "VkSurfaceKHR VulkanRenderer::CreateFramebufferSurface("
    "std::atomic<void*> g_emucoredTvWindow = nullptr; // the window that shows the TV picture now\nstd::atomic_bool g_emucoredPadChanged = false; // set by the bridge, cleared once the GPU thread has followed\n\nVkSurfaceKHR VulkanRenderer::CreateFramebufferSurface(")
emucored_replace_checked(source "\tif (chainInfo.surfaceWasLost)\n\t\tstateChanged = true;\n"
    "\tif (mainWindow && g_emucoredTvWindow.load() != WindowSystem::GetWindowInfo().canvas_main.surface.load())\n\t\tchainInfo.surfaceWasLost = true;\n\tif (chainInfo.surfaceWasLost)\n\t\tstateChanged = true;\n")
emucored_replace_checked(source "\tif(!skipCreate)\n\t{\n\t\tchainInfo.Create();\n\t}"
    "\tif(!skipCreate)\n\t{\n\t\twhile (true)\n\t\t{\n\t\t\tauto& window = WindowSystem::GetWindowInfo().canvas_main.surface;\n\t\t\tvoid* const tried = window.load();\n\t\t\ttry\n\t\t\t{\n\t\t\t\tchainInfo.Create();\n\t\t\t\tbreak;\n\t\t\t}\n\t\t\tcatch (const std::exception&)\n\t\t\t{\n\t\t\t\tif (!mainWindow)\n\t\t\t\t\tthrow;\n\t\t\t\t// the window went away in between: wait for the next one\n\t\t\t\tchainInfo.Cleanup();\n\t\t\t\tchainInfo.surfaceWasLost = true;\n\t\t\t\twindow.wait(tried);\n\t\t\t}\n\t\t}\n\t}")
set(follow_pad "\tif (g_emucoredPadChanged.load())\n\t{\n\t\tSubmitCommandBuffer();\n\t\tWaitDeviceIdle();\n\t\tm_padSwapchainInfo.reset();\n\t\tif (WindowSystem::GetWindowInfo().canvas_pad.surface.load() != nullptr)\n\t\t{\n\t\t\tint padWidth, padHeight;\n\t\t\tWindowSystem::GetPadWindowPhysSize(padWidth, padHeight);\n\t\t\ttry\n\t\t\t{\n\t\t\t\tInitializeSurface({padWidth, padHeight}, false);\n\t\t\t}\n\t\t\tcatch (const std::exception& ex)\n\t\t\t{\n\t\t\t\tcemuLog_log(LogType::Force, \"GamePad window: {}\", ex.what());\n\t\t\t\tm_padSwapchainInfo.reset();\n\t\t\t}\n\t\t}\n\t\tg_emucoredPadChanged = false;\n\t}\n")
emucored_replace_checked(source "void VulkanRenderer::NotifyLatteCommandProcessorIdle()\n{\n"
    "void VulkanRenderer::NotifyLatteCommandProcessorIdle()\n{\n${follow_pad}\tif (IsSwapchainInfoValid(true) && g_emucoredTvWindow.load() != WindowSystem::GetWindowInfo().canvas_main.surface.load())\n\t\tUpdateSwapchainProperties(true);\n")
emucored_replace_checked(source "void VulkanRenderer::SwapBuffers(bool swapTV, bool swapDRC)\n{\n"
    "void VulkanRenderer::SwapBuffers(bool swapTV, bool swapDRC)\n{\n${follow_pad}")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.cpp "${source}")
emucored_wiiu_read(source Cafe/HW/Latte/Renderer/Vulkan/SwapchainInfoVk.cpp)
emucored_replace_checked(source "\tauto newSurface = VulkanRenderer::CreateFramebufferSurface(m_instance, windowHandleInfo, &m_currentWindow);\n\tvkDestroySurfaceKHR(m_instance, m_surface, nullptr);\n\tm_surface = newSurface;\n"
    "\tvkDestroySurfaceKHR(m_instance, m_surface, nullptr);\n\tm_surface = VK_NULL_HANDLE;\n\tm_surface = VulkanRenderer::CreateFramebufferSurface(m_instance, windowHandleInfo, &m_currentWindow);\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/SwapchainInfoVk.cpp "${source}")

# --- Messages reach the app -------------------------------------------------------------------------------
emucored_wiiu_read(source gui/androidgui/AndroidWindowSystem.cpp)
emucored_replace_checked(source "std::optional<WindowSystem::ErrorCategory> /*errorId*/)\n{\n}"
    "std::optional<WindowSystem::ErrorCategory> /*errorId*/)\n{\n\tEmuCoreD_ShowCoreMessage(message);\n}")
emucored_replace_checked(source "#include \"../interface/WindowSystem.h\"\n" "#include \"gui/interface/WindowSystem.h\"\nvoid EmuCoreD_ShowCoreMessage(std::string_view message);\n")
emucored_wiiu_use(CemuAndroidGui gui/androidgui/AndroidWindowSystem.cpp "${source}")
# Player builds keep the core's log in its own file only.
if(NOT EMUCORED_DIAGNOSTICS)
    emucored_wiiu_read(source Cemu/Logging/CemuLogging.cpp)
    emucored_replace_checked(source "\t__android_log_write(ANDROID_LOG_INFO, \"Cemu\", std::string(text).c_str());\n" "")
    emucored_wiiu_use(CemuComponents Cemu/Logging/CemuLogging.cpp "${source}")
endif()

add_library(emucored_wiiu SHARED
    "${BRIDGE_DIR}/WiiUEvents.cpp" "${BRIDGE_DIR}/WiiUFiles.cpp" "${BRIDGE_DIR}/WiiUInput.cpp"
    "${BRIDGE_DIR}/WiiUOptions.cpp" "${BRIDGE_DIR}/WiiUPacks.cpp" "${BRIDGE_DIR}/WiiUProbe.cpp"
    "${BRIDGE_DIR}/WiiURuntime.cpp" "${BRIDGE_DIR}/WiiUJni.cpp")
target_precompile_headers(emucored_wiiu PRIVATE "${CORE_SRC}/Common/precompiled.h")
target_include_directories(emucored_wiiu PRIVATE "${CORE_SRC}" "${BRIDGE_DIR}")
target_compile_definitions(emucored_wiiu PRIVATE VK_USE_PLATFORM_ANDROID_KHR
    EMUCORED_DIAGNOSTICS=$<BOOL:${EMUCORED_DIAGNOSTICS}>)
target_compile_options(emucored_wiiu PRIVATE -Wno-multichar -Wno-invalid-offsetof -Wno-switch -Wno-ignored-attributes
    -Wno-ambiguous-reversed-operator -Wno-deprecated-enum-enum-conversion)
target_link_libraries(emucored_wiiu PRIVATE CemuCommon CemuAudio CemuComponents CemuCafe CemuBin CemuGui
    CemuInput CemuConfig CemuUtil ZArchive::zarchive stb android log mediandk)
target_link_options(emucored_wiiu PRIVATE "-Wl,--no-undefined" "-Wl,--exclude-libs,ALL" "-Wl,-z,max-page-size=16384"
    "-Wl,-Bsymbolic-functions" "-Wl,--version-script=${BRIDGE_DIR}/exports.map")
set_property(TARGET emucored_wiiu APPEND PROPERTY LINK_DEPENDS "${BRIDGE_DIR}/exports.map")
