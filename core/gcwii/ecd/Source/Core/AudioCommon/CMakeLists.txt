add_library(audiocommon
  AndroidSoundStream.cpp
  AndroidSoundStream.h
  AudioCommon.cpp
  AudioCommon.h
  Enums.h
  Microphone.cpp
  Microphone.h
  Mixer.cpp
  Mixer.h
  SurroundDecoder.cpp
  SurroundDecoder.h
  NullSoundStream.cpp
  NullSoundStream.h
  WaveFile.cpp
  WaveFile.h
)

# core/common of EmuCoreD: the sound output of all cores
target_include_directories(audiocommon PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../../../../../common")
target_link_libraries(audiocommon PRIVATE aaudio OpenSLES)

if(WIN32)
  target_sources(audiocommon PRIVATE
    # ECD loads openal32.dll at runtime
    OpenALStream.cpp
    OpenALStream.h

    WASAPIStream.cpp
    WASAPIStream.h
  )
endif()

target_link_libraries(audiocommon
PUBLIC
  common

PRIVATE
  FreeSurround)

if(MSVC)
  # Add precompiled header
  target_link_libraries(audiocommon PRIVATE use_pch)
endif()
