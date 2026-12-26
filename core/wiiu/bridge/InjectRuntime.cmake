# SPDX-License-Identifier: GPL-3.0-or-later
# Runs right after project() of ecd/CMakeLists.txt.
option(EMUCORED_DIAGNOSTICS "Enable development diagnostics" OFF)
add_compile_definitions(EMUCORED_DIAGNOSTICS=$<BOOL:${EMUCORED_DIAGNOSTICS}>)
foreach(feature ENABLE_LIBUSB USE_SANITIZERS BUILD_TESTS BUILD_TOOLS)
    set(${feature} OFF CACHE BOOL "EmuCoreD embedded runtime" FORCE)
endforeach()
cmake_language(EVAL CODE "cmake_language(DEFER CALL include \"${CMAKE_CURRENT_LIST_DIR}/Runtime.cmake\")")
# zlib's own package file names its static library differently from what curl and Boost ask for: CMake's finder
# provides the usual name first.
find_package(ZLIB MODULE REQUIRED)
