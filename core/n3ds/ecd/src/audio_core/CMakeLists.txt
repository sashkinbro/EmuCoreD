add_library(audio_core STATIC EXCLUDE_FROM_ALL
    audio_types.h
    codec.cpp
    codec.h
    csnd.cpp
    csnd.h
    dsp_interface.cpp
    dsp_interface.h
    hle/aac_decoder.cpp
    hle/aac_decoder.h
    hle/common.h
    hle/decoder.cpp
    hle/decoder.h
    hle/effects.cpp
    hle/effects.h
    hle/filter.cpp
    hle/filter.h
    hle/hle.cpp
    hle/hle.h
    hle/mixers.cpp
    hle/mixers.h
    hle/shared_memory.h
    hle/source.cpp
    hle/source.h
    hle/surround.cpp
    hle/surround.h
    hle/surround_tables.h
    lle/lle.cpp
    lle/lle.h
    input.h
    input_details.cpp
    input_details.h
    interpolate.cpp
    interpolate.h
    null_input.h
    null_sink.h
    polyphase_tables.h
    precompiled_headers.h
    sink.h
    sink_details.cpp
    sink_details.h
    static_input.cpp
    static_input.h
    time_stretch.cpp
    time_stretch.h

    android_input.cpp
    android_input.h
    android_sink.cpp
    android_sink.h
    $<$<BOOL:${ENABLE_OPENAL}>:openal_input.cpp openal_input.h openal_sink.cpp openal_sink.h>
)

create_target_directory_groups(audio_core)

target_link_libraries(audio_core PUBLIC ecd_common ecd_core)
target_link_libraries(audio_core PRIVATE SoundTouch teakra)
if(USE_SYSTEM_FAAD)
    target_link_libraries(audio_core PRIVATE faad)
else()
    target_link_libraries(audio_core PRIVATE faad2)
endif()

# core/common of EmuCoreD: the sound output of all cores
target_include_directories(audio_core PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../../../../common")
target_link_libraries(audio_core PRIVATE aaudio OpenSLES)

if(ENABLE_OPENAL)
    target_link_libraries(audio_core PRIVATE OpenAL)
    target_compile_definitions(audio_core PUBLIC HAVE_OPENAL)
    add_definitions(-DAL_LIBTYPE_STATIC)
endif()

if (ECD_USE_PRECOMPILED_HEADERS)
    target_precompile_headers(audio_core PRIVATE precompiled_headers.h)
endif()
