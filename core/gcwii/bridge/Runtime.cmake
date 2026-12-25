# SPDX-License-Identifier: GPL-3.0-or-later
set(BRIDGE_DIR "${CMAKE_CURRENT_LIST_DIR}")
# Own UI supplies Android input. Exclude the upstream Java device enumerator,
# USB adapter JNI and Android class cache; none of upstream's UI is packaged.
get_target_property(input_sources inputcommon SOURCES)
list(FILTER input_sources EXCLUDE REGEX "ControllerInterface/Android/Android.cpp$|GCAdapter.cpp$")
set_property(TARGET inputcommon PROPERTY SOURCES "${input_sources}")
get_target_property(input_definitions inputcommon COMPILE_DEFINITIONS)
list(FILTER input_definitions EXCLUDE REGEX "CIFACE_USE_ANDROID")
set_property(TARGET inputcommon PROPERTY COMPILE_DEFINITIONS "${input_definitions}")
target_sources(inputcommon PRIVATE "${BRIDGE_DIR}/AdapterDevices.cpp")
get_target_property(core_sources core SOURCES)
list(FILTER core_sources EXCLUDE REGEX "HW/WiimoteReal/IOAndroid.cpp$|^State.cpp$")
set_property(TARGET core PROPERTY SOURCES "${core_sources}")
target_sources(core PRIVATE "${BRIDGE_DIR}/WiiDevices.cpp")
set_property(TARGET androidcommon PROPERTY SOURCES "${BRIDGE_DIR}/AndroidServices.cpp")

# The public upstream state API queues work and has no completion result. Extend
# a build-local copy so our JNI reports completed disk I/O and actual load status.
include("${CMAKE_CURRENT_LIST_DIR}/../../common/diagnostics.cmake")
file(READ "${CMAKE_SOURCE_DIR}/Source/Core/Core/State.cpp" state_source)
emucored_replace_checked(state_source "static void LoadAsFromCore(Core::System& system, std::string filename)"
  "static bool LoadAsFromCore(Core::System& system, std::string filename)")
emucored_replace_checked(state_source "if (s_on_after_load_callback)\n    s_on_after_load_callback();\n}"
  "if (s_on_after_load_callback)\n    s_on_after_load_callback();\n  return loaded_successfully;\n}")
emucored_replace_checked(state_source "static void CompressAndDumpState("
  "static std::atomic<bool> s_emucored_dump_ok{false};\nstatic void CompressAndDumpState(")
emucored_replace_checked(state_source "  if (!f.IsGood())\n    Core::DisplayMessage(\"Failed to write state file\", 2000);\n"
  "  bool written = f.IsGood();\n  if (!written)\n    Core::DisplayMessage(\"Failed to write state file\", 2000);\n")
emucored_replace_checked(state_source "  if (!f.Close())\n    Core::DisplayMessage(\"Failed to close state file\", 2000);\n"
  "  if (!f.Close())\n  {\n    written = false;\n    Core::DisplayMessage(\"Failed to close state file\", 2000);\n  }\n")
emucored_replace_checked(state_source "    const std::filesystem::path temp_path(StringToPath(filename));\n"
  "    s_emucored_dump_ok = written;\n    const std::filesystem::path temp_path(StringToPath(filename));\n")
# Re-run the copy when either input changes; otherwise the build keeps a stale
# EmuCoreDState.cpp after edits to the completion code.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/Source/Core/Core/State.cpp" "${BRIDGE_DIR}/StateCompletion.inc")
file(READ "${BRIDGE_DIR}/StateCompletion.inc" state_extension)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDState.cpp" "#include <atomic>\n${state_source}\n${state_extension}")
target_sources(core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDState.cpp")

# A Wii game that looks for an SD card gets an empty one of 128 MB. Leave its free space unwritten:
# the file takes a few kilobytes and the game does not wait for the storage.
set(sd_source_path "${CMAKE_SOURCE_DIR}/Source/Core/Common/SDCardUtil.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sd_source_path}")
file(READ "${sd_source_path}" sd_source)
emucored_replace_checked(sd_source "  if (!write_empty(file, sectors_per_disk - RESERVED_SECTORS - 2 * sectors_per_fat))"
  "  if (!file.Flush() || !file.Resize(disk_size))")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDSDCardUtil.cpp" "${sd_source}")
emucored_use_source(common "${sd_source_path}" "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDSDCardUtil.cpp")

# ECD makes one "ready to show" semaphore for every image of the first swap chain and never adds
# more. The window that Android gives back to a returning game may have more images, and the driver
# crashed on the missing one. An Android buffer queue has 64 slots at most.
set(vk_commands_path "${CMAKE_SOURCE_DIR}/Source/Core/VideoBackends/Vulkan/CommandBufferManager.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${vk_commands_path}")
file(READ "${vk_commands_path}" vk_commands)
emucored_replace_checked(vk_commands "  m_present_semaphores.reserve(swapchain_image_count);"
  "  swapchain_image_count = 64;\n  m_present_semaphores.reserve(swapchain_image_count);")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDCommandBufferManager.cpp" "${vk_commands}")
emucored_use_source(videovulkan "${vk_commands_path}" "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDCommandBufferManager.cpp")

# The GPU thread saw that new commands had arrived before it could see the commands themselves: ARM may
# reorder the two reads. It then decoded what the queue held a lap earlier and stopped for good, so the
# game froze on its next "drawing done" wait (Mario Party 7 on the board). Acquire pairs with the CPU
# thread's fetch_add and keeps the reads in order.
set(fifo_path "${CMAKE_SOURCE_DIR}/Source/Core/VideoCommon/Fifo.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${fifo_path}")
file(READ "${fifo_path}" fifo_source)
emucored_replace_checked(fifo_source
  "fifo.bFF_GPReadEnable.load(std::memory_order_relaxed) &&\n                 fifo.CPReadWriteDistance.load(std::memory_order_relaxed) &&\n                 !AtBreakpoint(m_system))"
  "fifo.bFF_GPReadEnable.load(std::memory_order_acquire) &&\n                 fifo.CPReadWriteDistance.load(std::memory_order_acquire) &&\n                 !AtBreakpoint(m_system))")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDFifo.cpp" "${fifo_source}")
emucored_use_source(videocommon "${fifo_path}" "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDFifo.cpp")
# Games that fill a separate buffer hand it over through the registers instead, so those writes release.
set(cp_path "${CMAKE_SOURCE_DIR}/Source/Core/VideoCommon/CommandProcessor.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${cp_path}")
file(READ "${cp_path}" cp_source)
emucored_replace_checked(cp_source
  "(static_cast<u32>(highbits) << 16),\n            std::memory_order_relaxed);"
  "(static_cast<u32>(highbits) << 16),\n            std::memory_order_release);")
emucored_replace_checked(cp_source
  "m_fifo.bFF_GPReadEnable.store(m_cp_ctrl_reg.GPReadEnable, std::memory_order_relaxed);"
  "m_fifo.bFF_GPReadEnable.store(m_cp_ctrl_reg.GPReadEnable, std::memory_order_release);")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDCommandProcessor.cpp" "${cp_source}")
emucored_use_source(videocommon "${cp_path}" "${CMAKE_CURRENT_BINARY_DIR}/EmuCoreDCommandProcessor.cpp")

add_library(emucored_gcwii SHARED "${BRIDGE_DIR}/EcdRuntime.cpp"
  "${BRIDGE_DIR}/../../common/android_adpf.cpp")
target_compile_features(emucored_gcwii PRIVATE cxx_std_23)
target_include_directories(emucored_gcwii PRIVATE
  "${CMAKE_SOURCE_DIR}/Source/Core" "${CMAKE_SOURCE_DIR}/Source/Android"
  "${CMAKE_SOURCE_DIR}/Externals/VulkanMemoryAllocator/include")
target_compile_definitions(emucored_gcwii PRIVATE ANDROID=1)
target_link_libraries(emucored_gcwii PRIVATE uicommon core inputcommon androidcommon android log EGL)
target_link_options(emucored_gcwii PRIVATE "-Wl,--no-undefined" "-Wl,--exclude-libs,ALL" "-Wl,-z,max-page-size=16384")
# Only our JNI entrypoints are exported; bundled engines keep their C++ symbols local.
target_link_options(emucored_gcwii PRIVATE "-Wl,--version-script=${BRIDGE_DIR}/exports.map")
set_property(TARGET emucored_gcwii APPEND PROPERTY LINK_DEPENDS "${BRIDGE_DIR}/exports.map")
ecd_profile_writer(emucored_gcwii gcwii)

include("${CMAKE_CURRENT_LIST_DIR}/Diagnostics.cmake")
