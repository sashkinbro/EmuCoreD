add_library(emucored_ds SHARED
    ds_jni.cpp
    ds_emulator.cpp
    ds_presenter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../common/android_adpf.cpp
    platform_android.cpp
    ecd_android_stubs.cpp
    renderer/VulkanOutput.cpp
    renderer/VulkanSurfacePresenter.cpp
    renderer/VulkanRetroArchFilterChainStub.cpp
)

target_include_directories(emucored_ds PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../common
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer
)

target_compile_definitions(emucored_ds PRIVATE
    ECD_GL_HEADER=<GLES3/gl32.h>
)

target_link_libraries(emucored_ds PRIVATE
    core
    android
    log
    aaudio
    OpenSLES
    EGL
    GLESv3
)

set_target_properties(emucored_ds PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "emucored_ds"
)

# Only the entry points of the app leave the library: calls inside of it become direct and the compiler may inline them.
target_link_options(emucored_ds PRIVATE "-Wl,-z,max-page-size=16384"
    "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
set_target_properties(emucored_ds PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
ecd_profile_writer(emucored_ds nds)
