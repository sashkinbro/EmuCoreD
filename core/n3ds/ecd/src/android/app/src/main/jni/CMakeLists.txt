add_library(ecd-android SHARED
    android_common/android_common.cpp
    android_common/android_common.h
    applets/mii_selector.cpp
    applets/mii_selector.h
    applets/swkbd.cpp
    applets/swkbd.h
    input_manager.cpp
    input_manager.h
    camera/ndk_camera.cpp
    camera/ndk_camera.h
    camera/still_image_camera.cpp
    camera/still_image_camera.h
    cheats/cheat.cpp
    cheats/cheat.h
    cheats/cheat_engine.cpp
    config.cpp
    config.h
    default_ini.h
    emu_window/emu_window.cpp
    emu_window/emu_window.h
    game_info.cpp
    id_cache.cpp
    id_cache.h
    multiplayer.cpp
    multiplayer.h
    jni_setting_keys.cpp
    native.cpp
    ndk_motion.cpp
    ndk_motion.h
    system_save_game.cpp
    native_log.cpp
    # Shared EmuCoreD ADPF hint session helper.
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../../../common/android_adpf.cpp
)
target_include_directories(ecd-android PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../../../common)

target_link_libraries(ecd-android PRIVATE audio_core ecd_common ecd_core input_common librashader-headers network cryptopp)
target_link_libraries(ecd-android PRIVATE android camera2ndk inih jnigraphics log mediandk yuv)

# EmuCoreD ships the core's own Android bridge under the EmuCoreD library name.
set_target_properties(ecd-android PROPERTIES OUTPUT_NAME "emucore_core")

# Only the entry points of the app leave the library: calls inside of it become direct and the compiler may inline them.
target_link_options(ecd-android PRIVATE "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
set_target_properties(ecd-android PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/exports.map")

ecd_profile_writer(ecd-android n3ds)

if (ENABLE_OPENGL)
    target_sources(ecd-android PRIVATE
        emu_window/emu_window_gl.cpp
        emu_window/emu_window_gl.h
    )
    target_link_libraries(ecd-android PRIVATE EGL glad)
endif()
if (ENABLE_VULKAN)
    target_sources(ecd-android PRIVATE
        emu_window/emu_window_vk.cpp
        emu_window/emu_window_vk.h
    )
    if ("arm64" IN_LIST ARCHITECTURE)
        target_link_libraries(ecd-android PRIVATE adrenotools)
    endif()
endif()

set(CPACK_PACKAGE_EXECUTABLES ${CPACK_PACKAGE_EXECUTABLES} ecd-android)
