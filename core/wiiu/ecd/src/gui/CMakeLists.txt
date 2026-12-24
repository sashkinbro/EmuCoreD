add_library(EcdGui INTERFACE)
target_include_directories(EcdGui INTERFACE "interface")

add_subdirectory(androidgui)
target_link_libraries(EcdGui INTERFACE EcdAndroidGui)
