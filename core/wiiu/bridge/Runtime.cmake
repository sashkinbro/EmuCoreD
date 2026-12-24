# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the library of the app from the core and the bridge. Included at the end of ecd/CMakeLists.txt.
set(BRIDGE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(CORE_SRC "${CMAKE_SOURCE_DIR}/src")

# Parts of the bridge that the core itself calls. The core includes their headers as "bridge/<name>.h".
get_filename_component(emucored_wiiu_root "${BRIDGE_DIR}/.." ABSOLUTE)
foreach(part EcdCafe EcdComponents EcdUtil)
    target_include_directories(${part} PRIVATE "${emucored_wiiu_root}")
endforeach()
target_compile_definitions(EcdComponents PRIVATE EMUCORED_DIAGNOSTICS=$<BOOL:${EMUCORED_DIAGNOSTICS}>)
target_sources(EcdComponents PRIVATE "${BRIDGE_DIR}/WiiUConsoleKey.cpp")
target_sources(EcdCafe PRIVATE "${BRIDGE_DIR}/DisplayPhase.cpp" "${BRIDGE_DIR}/GpuState.cpp"
    "${BRIDGE_DIR}/HiddenScreen.cpp"
    "${BRIDGE_DIR}/PendingClears.cpp" "${BRIDGE_DIR}/QuickSave.cpp" "${BRIDGE_DIR}/ResolutionScale.cpp" "${BRIDGE_DIR}/ShaderFixes.cpp" "${BRIDGE_DIR}/WildValues.cpp"
    "${BRIDGE_DIR}/SoundMixes.cpp" "${BRIDGE_DIR}/StateFile.cpp")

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
target_link_libraries(emucored_wiiu PRIVATE EcdCommon EcdAudio EcdComponents EcdCafe EcdBin EcdGui
    EcdInput EcdConfig EcdUtil ZArchive::zarchive stb android log mediandk)
target_link_options(emucored_wiiu PRIVATE "-Wl,--no-undefined" "-Wl,--exclude-libs,ALL" "-Wl,-z,max-page-size=16384"
    "-Wl,-Bsymbolic-functions" "-Wl,--version-script=${BRIDGE_DIR}/exports.map")
set_property(TARGET emucored_wiiu APPEND PROPERTY LINK_DEPENDS "${BRIDGE_DIR}/exports.map")

# Tools for development, built by oracle/build.sh into a folder of their own. Linked quickly instead of optimally.
option(EMUCORED_WIIU_ORACLE "Build the recompiler and renderer checks" OFF)
if(EMUCORED_WIIU_ORACLE)
    set_target_properties(EcdCommon EcdAudio EcdComponents EcdCafe EcdBin EcdGui EcdAndroidGui EcdInput EcdConfig
        EcdUtil emucored_wiiu PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF INTERPROCEDURAL_OPTIMIZATION OFF)
    include("${BRIDGE_DIR}/../oracle/Oracle.cmake")
    set_target_properties(wiiu_oracle PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)
endif()
