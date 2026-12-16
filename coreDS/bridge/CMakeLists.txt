add_library(emucored_ds SHARED
    ds_jni.cpp
    ds_emulator.cpp
    ds_presenter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-common/android_adpf.cpp
    platform_android.cpp
    melonds_android_stubs.cpp
    renderer/VulkanOutput.cpp
    renderer/VulkanSurfacePresenter.cpp
    renderer/VulkanRetroArchFilterChainStub.cpp
)

target_include_directories(emucored_ds PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core-common
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer
)

target_compile_definitions(emucored_ds PRIVATE
    MELONDS_GL_HEADER=<GLES3/gl32.h>
)

target_link_libraries(emucored_ds PRIVATE
    core
    android
    log
    aaudio
    EGL
    GLESv3
)

set_target_properties(emucored_ds PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "emucored_ds"
)

target_link_options(emucored_ds PRIVATE "-Wl,-z,max-page-size=16384")
