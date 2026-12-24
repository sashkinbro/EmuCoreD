add_library(EcdConfig
    ActiveSettings.cpp
    ActiveSettings.h
    EcdConfig.cpp
    EcdConfig.h
    ConfigValue.h
    LaunchSettings.cpp
    LaunchSettings.h
    NetworkSettings.cpp
    NetworkSettings.h
    XMLConfig.h
)

ecd_use_precompiled_header(EcdConfig)

target_include_directories(EcdConfig PUBLIC "../")

target_link_libraries(EcdConfig PRIVATE
	EcdCommon
    EcdGui
    Boost::program_options
)
