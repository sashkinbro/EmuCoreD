cmake_minimum_required(VERSION 3.22)

project(EmuCoreDS LANGUAGES C CXX ASM)
include(${CMAKE_CURRENT_SOURCE_DIR}/../common/profile.cmake)

option(EMUCORED_DIAGNOSTICS "Compile diagnostic logging and dump tools" OFF)
option(EMUCORED_BUILD_DS_TOOLS "Build standalone DS JIT difftest and benchmark CLI" OFF)
add_compile_definitions(EMUCORED_DIAGNOSTICS=$<BOOL:${EMUCORED_DIAGNOSTICS}>)

set(ENABLE_GDBSTUB OFF CACHE BOOL "" FORCE)
set(ENABLE_JIT ON CACHE BOOL "" FORCE)
set(ENABLE_JIT_PROFILING OFF CACHE BOOL "" FORCE)
set(ENABLE_OGLRENDERER OFF CACHE BOOL "" FORCE)
set(ENABLE_LTO OFF CACHE BOOL "" FORCE)
add_compile_definitions(ECD_GL_HEADER=<GLES3/gl32.h>)
add_compile_definitions(VK_NO_PROTOTYPES)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../n3ds/ecd/externals/libadrenotools ${CMAKE_CURRENT_BINARY_DIR}/adrenotools)
add_subdirectory(ecd)
target_compile_definitions(core PRIVATE ECD_HAS_ADRENOTOOLS=1)
target_link_libraries(core PRIVATE adrenotools)

add_subdirectory(bridge)

if (ANDROID AND EMUCORED_BUILD_DS_TOOLS)
    add_executable(emucored_ds_jit_difftest
        tests/ds_jit_difftest.cpp
        bridge/platform_android.cpp
        ../common/android_adpf.cpp
        bridge/ecd_android_stubs.cpp
        bridge/renderer/VulkanOutput.cpp
        bridge/renderer/VulkanSurfacePresenter.cpp
        bridge/renderer/VulkanRetroArchFilterChainStub.cpp
    )
    target_include_directories(emucored_ds_jit_difftest PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common
        ${CMAKE_CURRENT_SOURCE_DIR}/bridge
        ${CMAKE_CURRENT_SOURCE_DIR}/bridge/renderer
    )
    target_compile_definitions(emucored_ds_jit_difftest PRIVATE
        ECD_GL_HEADER=<GLES3/gl32.h>
    )
    target_link_libraries(emucored_ds_jit_difftest PRIVATE
        core
        android
        log
        EGL
        GLESv3
    )
    set_target_properties(emucored_ds_jit_difftest PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
    )
    target_compile_options(emucored_ds_jit_difftest PRIVATE
        $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:-flto=thin>
    )
    target_link_options(emucored_ds_jit_difftest PRIVATE
        $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:-flto=thin>
    )

    # the sound mixer: stopping only where a capture unit records against stopping at every timer edge
    add_executable(emucored_ds_spu_test
        tests/ds_spu_test.cpp
        bridge/platform_android.cpp
        ../common/android_adpf.cpp
        bridge/ecd_android_stubs.cpp
        bridge/renderer/VulkanOutput.cpp
        bridge/renderer/VulkanSurfacePresenter.cpp
        bridge/renderer/VulkanRetroArchFilterChainStub.cpp
    )
    target_include_directories(emucored_ds_spu_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../common
        ${CMAKE_CURRENT_SOURCE_DIR}/bridge
        ${CMAKE_CURRENT_SOURCE_DIR}/bridge/renderer
    )
    target_compile_definitions(emucored_ds_spu_test PRIVATE ECD_GL_HEADER=<GLES3/gl32.h>)
    target_link_libraries(emucored_ds_spu_test PRIVATE core android log EGL GLESv3)
    set_target_properties(emucored_ds_spu_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
endif()
