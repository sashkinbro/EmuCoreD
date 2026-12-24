add_library(EcdAndroidGui
    AndroidWindowSystem.cpp
    AndroidWindowSystem.h
)

ecd_use_precompiled_header(EcdAndroidGui)

target_link_libraries(EcdAndroidGui PRIVATE
	EcdAudio
	EcdCafe
	EcdCommon
	EcdComponents
	EcdConfig
	EcdInput
	EcdResource
	EcdUtil
)