# Takes the place of BUILD_SHARED_LIBRARY: swaps the two files CMake changed for this build
# (sources.cmake) and hands over to the NDK. They still include their neighbours by relative path.
LOCAL_SRC_FILES := $(filter-out %/libretro/libretro.c %/audio_libretro/audio_backend_libretro.c,$(LOCAL_SRC_FILES)) \
    $(EMUCORED_SOURCES)/libretro.c $(EMUCORED_SOURCES)/audio_backend_libretro.c
LOCAL_C_INCLUDES += $(ROOT_DIR)/libretro $(ROOT_DIR)/custom/mupen64plus-core/plugin/audio_libretro
include $(EMUCORED_BUILD_SHARED_LIBRARY)
