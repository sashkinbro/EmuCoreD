add_library(EcdAudio
	IAudioAPI.cpp
	IAudioAPI.h
	IAudioInputAPI.cpp
	IAudioInputAPI.h
)

ecd_use_precompiled_header(EcdAudio)

if(ENABLE_CUBEB)
	target_sources(EcdAudio PRIVATE
		CubebAPI.cpp
		CubebAPI.h
		CubebInputAPI.cpp
		CubebInputAPI.h
	)
	#add_compile_definitions(HAS_CUBEB)
endif()

target_include_directories(EcdAudio PUBLIC "../")

target_link_libraries(EcdAudio PRIVATE
	EcdCommon
	EcdGui
)

if(ENABLE_CUBEB)
	# PUBLIC because cubeb.h/cubeb.h is included in CubebAPI.h
	target_link_libraries(EcdAudio PUBLIC cubeb::cubeb)
endif()
