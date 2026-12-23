# SPDX-License-Identifier: GPL-3.0-or-later
# Runs at upstream project(), without editing the pinned upstream checkout.
option(EMUCORED_DIAGNOSTICS "Enable development diagnostics" OFF)
foreach(feature ENABLE_LIBUSB USE_SANITIZERS BUILD_TESTS BUILD_TOOLS)
    set(${feature} OFF CACHE BOOL "EmuCoreD embedded runtime" FORCE)
endforeach()
set(ENABLE_CUBEB ON CACHE BOOL "Android audio" FORCE)
set(BUNDLE_SPEEX ON CACHE BOOL "The resampler that comes with cubeb" FORCE)
cmake_language(EVAL CODE "cmake_language(DEFER CALL include \"${CMAKE_CURRENT_LIST_DIR}/Runtime.cmake\")")
# zlib's own package file names its static library differently from what curl and Boost ask for: CMake's finder
# provides the usual name first.
find_package(ZLIB MODULE REQUIRED)
