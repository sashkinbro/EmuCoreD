# SPDX-License-Identifier: GPL-3.0-or-later
# The core finds its libraries through vcpkg. This file joins vcpkg's toolchain with the NDK's and points
# both at the libraries that prepare_dependencies.ps1 built for Android 8.0 (API 26). Nothing is downloaded
# or built from here: with the libraries in place the native build works offline.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES EMUCORED_WIIU_WORK_DIR)
if(NOT EMUCORED_WIIU_WORK_DIR)
    message(FATAL_ERROR "EMUCORED_WIIU_WORK_DIR is not set: the folder used with coreWiiU/prepare_dependencies.ps1")
endif()
get_filename_component(EMUCORED_WIIU_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# The libraries must come from the recipe in this checkout, not from an older one.
set(emucored_stamp "${EMUCORED_WIIU_WORK_DIR}/inst/emucored-recipe.txt")
set(emucored_how "run coreWiiU/prepare_dependencies.ps1 (see coreWiiU/README.md)")
if(NOT EXISTS "${emucored_stamp}")
    message(FATAL_ERROR "The Wii U core's libraries are missing in ${EMUCORED_WIIU_WORK_DIR}: ${emucored_how}")
endif()
file(STRINGS "${emucored_stamp}" emucored_recipe)
foreach(line IN LISTS emucored_recipe)
    if(line MATCHES "^([0-9a-f]+) (.+)$")
        set(emucored_expected "${CMAKE_MATCH_1}")
        set(emucored_file "${EMUCORED_WIIU_ROOT}/bridge/vcpkg/${CMAKE_MATCH_2}")
        set(emucored_actual "")
        if(EXISTS "${emucored_file}")
            file(SHA256 "${emucored_file}" emucored_actual)
        endif()
        if(NOT emucored_actual STREQUAL emucored_expected)
            message(FATAL_ERROR "The Wii U core's libraries were built from an older recipe (${CMAKE_MATCH_2}): ${emucored_how}")
        endif()
    endif()
endforeach()

set(VCPKG_MANIFEST_MODE OFF)
set(VCPKG_TARGET_TRIPLET emucored-arm64-android)
set(VCPKG_INSTALLED_DIR "${EMUCORED_WIIU_WORK_DIR}/inst")
set(VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_LIST_DIR}/vcpkg/triplets")
set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${ANDROID_NDK}/build/cmake/android.toolchain.cmake")
if(NOT ANDROID_NDK)
    set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${CMAKE_ANDROID_NDK}/build/cmake/android.toolchain.cmake")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ANDROID_NDK CMAKE_ANDROID_NDK)
# The core's find_package() calls rely on vcpkg's own package files.
set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)
include("${EMUCORED_WIIU_ROOT}/fractal/dependencies/vcpkg/scripts/buildsystems/vcpkg.cmake")
