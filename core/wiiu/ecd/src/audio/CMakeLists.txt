add_library(EcdAudio
	AudioOutput.cpp
	AudioOutput.h
)

ecd_use_precompiled_header(EcdAudio)

target_include_directories(EcdAudio PUBLIC "../" "${CMAKE_CURRENT_LIST_DIR}/../../../../common")

target_link_libraries(EcdAudio PRIVATE
	EcdCommon
	EcdGui
	aaudio
	OpenSLES
)
