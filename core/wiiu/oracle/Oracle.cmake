# SPDX-License-Identifier: GPL-3.0-or-later
# Development tools for the device's shell. See oracle/README.md. Never built with the app.
add_executable(wiiu_oracle "${CMAKE_CURRENT_LIST_DIR}/OracleMain.cpp" "${CMAKE_CURRENT_LIST_DIR}/CpuOracle.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/CheatOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/CopyOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/ThreadOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/TextureOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/WriteOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/SaveOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/TargetOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/HiddenOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/TouchOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/FileOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/GpuOracle.cpp" "${CMAKE_CURRENT_LIST_DIR}/GpuDevice.cpp")
target_precompile_headers(wiiu_oracle PRIVATE "${CORE_SRC}/Common/precompiled.h")
target_include_directories(wiiu_oracle PRIVATE "${CORE_SRC}")
target_compile_definitions(wiiu_oracle PRIVATE VK_USE_PLATFORM_ANDROID_KHR)
target_compile_options(wiiu_oracle PRIVATE -Wno-multichar -Wno-invalid-offsetof -Wno-switch -Wno-ignored-attributes
    -Wno-ambiguous-reversed-operator -Wno-deprecated-enum-enum-conversion)
target_link_libraries(wiiu_oracle PRIVATE EcdCommon EcdAudio EcdComponents EcdCafe EcdBin EcdGui
    EcdInput EcdConfig EcdUtil ZArchive::zarchive stb android log mediandk)
