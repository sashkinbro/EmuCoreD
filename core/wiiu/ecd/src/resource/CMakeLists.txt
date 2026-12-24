add_library(EcdResource)

ecd_use_precompiled_header(EcdResource)

# .S files are used for resource embedding, we can drop this once C/C++ #embed is generally available
enable_language(ASM)

target_sources(EcdResource PRIVATE
	embedded/fontawesome.S
	CafeDefaultFont.cpp
)

target_include_directories(EcdResource PUBLIC "../")

target_link_libraries(EcdResource PRIVATE EcdCommon)
