cmake_minimum_required(VERSION 3.25)

# used by CI script to set version:
set(EMULATOR_VERSION_MAJOR "0" CACHE STRING "")
set(EMULATOR_VERSION_MINOR "0" CACHE STRING "")
set(EMULATOR_VERSION_PATCH "0" CACHE STRING "")

set(THREADS_PREFER_PTHREAD_FLAG true) # needs to be set before vcpkg

add_definitions(-DEMULATOR_HASH=fe6cb383d)

project(Ecd VERSION 2.0.0)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_definitions($<$<CONFIG:Debug>:ECD_DEBUG_ASSERT>) # if build type is debug, set ECD_DEBUG_ASSERT

add_definitions(-DEMULATOR_VERSION_MAJOR=${EMULATOR_VERSION_MAJOR})
add_definitions(-DEMULATOR_VERSION_MINOR=${EMULATOR_VERSION_MINOR})
add_definitions(-DEMULATOR_VERSION_PATCH=${EMULATOR_VERSION_PATCH})

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# enable link time optimization for release builds
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)

# profile guided optimization of the emulator's own code (not the vcpkg dependencies, which vcpkg builds separately):
# ECD_PGO=generate builds an instrumented library that writes perf/../pgo/*.profraw while games run (see
# src/Cafe/HW/Latte/Core/LattePerfLog.cpp); ECD_PGO=<path to .profdata> optimizes with the merged profile
set(ECD_PGO "" CACHE STRING "PGO: empty (off), generate, or the path of a merged .profdata")
if(ECD_PGO STREQUAL "generate")
	add_compile_options(-fprofile-generate)
	add_link_options(-fprofile-generate)
	add_compile_definitions(ECD_PGO_GENERATE=1)
	message(STATUS "PGO: instrumented build")
elseif(ECD_PGO)
	if(NOT EXISTS "${ECD_PGO}")
		message(FATAL_ERROR "PGO profile not found: ${ECD_PGO}")
	endif()
	# A new profile has to rebuild every file: objects of two profiles do not link together.
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ECD_PGO}")
	file(MD5 "${ECD_PGO}" ECD_PGO_HASH)
	add_compile_definitions(ECD_PGO_PROFILE=0x${ECD_PGO_HASH})
	add_compile_options(-fprofile-use=${ECD_PGO} -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-profile-instr-missing)
	# The profile names static functions by their file relative to this folder. It has them with / and with \ .
	string(REGEX MATCHALL "/" slashes "${CMAKE_SOURCE_DIR}/")
	list(LENGTH slashes depth)
	add_compile_options("SHELL:-mllvm -static-func-strip-dirname-prefix=${depth}")
	add_link_options(-fprofile-use=${ECD_PGO})
	message(STATUS "PGO: optimized with ${ECD_PGO}")
endif()

option(ENABLE_LIBUSB "Build with libusb support" ON)

if (ENABLE_LIBUSB)
	add_compile_definitions(HAS_LIBUSB)
endif()

option(ENABLE_CUBEB "Enabled cubeb backend" ON)

find_package(Threads REQUIRED)
find_package(CURL REQUIRED)
find_package(pugixml REQUIRED)
find_package(RapidJSON REQUIRED)
find_package(Boost COMPONENTS program_options filesystem nowide context iostreams REQUIRED)
find_package(libzip REQUIRED)
find_package(glslang REQUIRED)
find_package(ZLIB REQUIRED)
find_package(zstd MODULE REQUIRED) # MODULE so that zstd::zstd is available
find_package(OpenSSL COMPONENTS Crypto SSL REQUIRED)
find_package(glm REQUIRED)
find_package(fmt 12.1 REQUIRED)
find_package(PNG REQUIRED)

# glslang versions older than 11.11.0 define targets without a namespace
if (NOT TARGET glslang::SPIRV AND TARGET SPIRV)
	add_library(glslang::SPIRV ALIAS SPIRV)
endif()

# Vulkan is the only renderer; its functions are loaded at runtime
include_directories("dependencies/Vulkan-Headers/include")
add_compile_definitions(VK_NO_PROTOTYPES)

if (ENABLE_CUBEB)
	if (NOT ENABLE_VCPKG)
	    find_package(cubeb)
	endif()
	if (NOT cubeb_FOUND)
		option(BUILD_TESTS "" OFF)
		option(BUILD_TOOLS "" OFF)
		option(BUNDLE_SPEEX "" OFF)
		set(USE_WINMM OFF CACHE BOOL "")
		add_subdirectory("dependencies/cubeb" EXCLUDE_FROM_ALL SYSTEM)
		add_library(cubeb::cubeb ALIAS cubeb)
	endif()
	add_compile_definitions("HAS_CUBEB=1")
endif()

add_subdirectory("dependencies/ih264d" EXCLUDE_FROM_ALL)

add_subdirectory("dependencies/xbyak_aarch64" EXCLUDE_FROM_ALL)

find_package(ZArchive QUIET)
if (NOT ZArchive_FOUND)
	add_subdirectory("dependencies/ZArchive" EXCLUDE_FROM_ALL)
endif()

add_subdirectory("dependencies/libadrenotools" EXCLUDE_FROM_ALL)
add_subdirectory("dependencies/stb" EXCLUDE_FROM_ALL)

add_subdirectory(src)
