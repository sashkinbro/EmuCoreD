cmake_minimum_required(VERSION 3.22)
project(EmuCoreN64 LANGUAGES CXX)

option(EMUCORED_DIAGNOSTICS "Enable development diagnostics" OFF)

if(NOT ANDROID OR NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Mupen64Plus-Next requires Android arm64-v8a")
endif()
if(CMAKE_HOST_WIN32)
    set(ndk_build "${ANDROID_NDK}/ndk-build.cmd")
else()
    set(ndk_build "${ANDROID_NDK}/ndk-build")
endif()
execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/mupen64plus"
    RESULT_VARIABLE revision_result OUTPUT_VARIABLE core_revision OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT revision_result EQUAL 0 OR NOT core_revision MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Cannot identify the Mupen64Plus-Next source revision")
endif()
execute_process(COMMAND git rev-parse --absolute-git-dir WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/mupen64plus"
    OUTPUT_VARIABLE core_git_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${core_git_dir}/HEAD")
# Neither renderer can be selected in the app.
set(n64_features "HAVE_PARALLEL_RDP=0" "HAVE_THR_AL=0")
# ndk-build does not rebuild objects when only the flags change, so they are part of the folder name.
# The same goes for the object that is linked in from the bridge.
set(n64_shader_source "${CMAKE_CURRENT_SOURCE_DIR}/bridge/shader_storage.cpp")
set(n64_revisions)
foreach(input "${n64_shader_source}" "${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake" "${CMAKE_CURRENT_SOURCE_DIR}/patched_sources.mk"
        "${CMAKE_CURRENT_SOURCE_DIR}/patches/gliden64-upstream.patch" "${CMAKE_CURRENT_SOURCE_DIR}/patches/gliden64-emucored.patch")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${input}")
    file(SHA256 "${input}" revision)
    string(APPEND n64_revisions " ${revision}")
endforeach()
string(SHA256 core_revision "${core_revision} ${n64_features}${n64_revisions}")
string(SUBSTRING "${core_revision}" 0 8 core_revision)
# NDK's Windows make can crash while traversing the much longer AGP paths.
# Keep each build type isolated while using short output paths on all hosts.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(n64_configuration d)
elseif(CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    set(n64_configuration r)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(n64_configuration o)
else()
    string(SHA256 n64_configuration "${CMAKE_BUILD_TYPE}")
    string(SUBSTRING "${n64_configuration}" 0 8 n64_configuration)
endif()
get_filename_component(n64_build "${CMAKE_CURRENT_SOURCE_DIR}/../build/n64/${n64_configuration}/${core_revision}" ABSOLUTE)
include(sources.cmake)
emucored_n64_sources("${CMAKE_CURRENT_SOURCE_DIR}/mupen64plus" "${n64_build}/src")
set(core_output "${n64_build}/libs/${ANDROID_ABI}/libretro.so")
add_library(n64_shader_storage OBJECT bridge/shader_storage.cpp)
target_compile_options(n64_shader_storage PRIVATE -fno-lto)
set(n64_shader_object "$<TARGET_OBJECTS:n64_shader_storage>")
set(n64_diagnostics_args)
set(n64_diagnostics_deps n64_shader_storage "${n64_shader_object}")
set(n64_lto_flags "")
if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    set(n64_lto_flags " -flto=thin")
endif()
set(n64_cflags "APP_CFLAGS=-O3${n64_lto_flags}")
set(n64_cppflags "APP_CPPFLAGS=-O3${n64_lto_flags}")
set(n64_ldflags "${n64_lto_flags}")
if(NOT EMUCORED_DIAGNOSTICS)
    # ParaLLEl has its own logcat fallback, independent of the libretro callback.
    # Wrap only calls from this shared library; leave Android and GPU drivers alone.
    add_library(n64_silent_logs OBJECT bridge/silent_logs.cpp)
    target_compile_options(n64_silent_logs PRIVATE -fno-lto)
    set(n64_silent_object "$<TARGET_OBJECTS:n64_silent_logs>")
    list(APPEND n64_diagnostics_args
        "APP_LDFLAGS=-Wl,--wrap=__android_log_print -Wl,--wrap=__android_log_vprint -Wl,--wrap=__android_log_write${n64_ldflags} \"${n64_silent_object}\" \"${n64_shader_object}\"")
    list(APPEND n64_diagnostics_deps n64_silent_logs "${n64_silent_object}")
else()
    list(APPEND n64_diagnostics_args "APP_LDFLAGS=${n64_lto_flags} \"${n64_shader_object}\"")
endif()
add_custom_command(OUTPUT "${core_output}"
    COMMAND "${ndk_build}"
        "NDK_PROJECT_PATH=${CMAKE_CURRENT_SOURCE_DIR}/mupen64plus"
        "APP_BUILD_SCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/Android.mk"
        "NDK_APPLICATION_MK=${CMAKE_CURRENT_SOURCE_DIR}/Application.mk"
        "NDK_OUT=${n64_build}/obj"
        "NDK_LIBS_OUT=${n64_build}/libs"
        "EMUCORED_CMAKE=${CMAKE_COMMAND}"
        "EMUCORED_SOURCES=${n64_build}/src"
        "VIDEODIR_GLIDEN64=${n64_build}/src/GLideN64"
        "${n64_cflags}"
        "${n64_cppflags}"
        ${n64_diagnostics_args}
        ${n64_features}
        "GLES3=1" "NDK_DEBUG=0" -j4
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/mupen64plus"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt" "${CMAKE_CURRENT_SOURCE_DIR}/Android.mk" "${CMAKE_CURRENT_SOURCE_DIR}/Application.mk" "${CMAKE_CURRENT_SOURCE_DIR}/gen_offsets.cmake" ${n64_diagnostics_deps}
    VERBATIM)
add_custom_target(n64_retro_build DEPENDS "${core_output}")
add_library(n64_retro SHARED IMPORTED GLOBAL)
set_target_properties(n64_retro PROPERTIES IMPORTED_LOCATION "${core_output}")
add_library(emucored_n64 SHARED bridge/bootstrap.cpp bridge/session.cpp)
target_compile_definitions(emucored_n64 PRIVATE EMUCORED_DIAGNOSTICS=$<BOOL:${EMUCORED_DIAGNOSTICS}>)
target_compile_features(emucored_n64 PRIVATE cxx_std_17)
target_include_directories(emucored_n64 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/mupen64plus/libretro-common/include" "${CMAKE_CURRENT_SOURCE_DIR}/../core-common")
target_link_libraries(emucored_n64 PRIVATE n64_retro android aaudio EGL GLESv3 log)
target_link_options(emucored_n64 PRIVATE "-Wl,-z,max-page-size=16384" "-Wl,--exclude-libs,ALL")
add_dependencies(emucored_n64 n64_retro_build)
