add_library(imguiImpl
	imgui_extension.cpp
	imgui_extension.h
)

target_sources(imguiImpl PRIVATE
	imgui_impl_vulkan.cpp
	imgui_impl_vulkan.h
)

ecd_use_precompiled_header(imguiImpl)

target_include_directories(imguiImpl PUBLIC "../")

# imgui source files
target_sources(imguiImpl PRIVATE
"../../dependencies/imgui/imgui.cpp"
"../../dependencies/imgui/imgui_draw.cpp"
"../../dependencies/imgui/imgui_tables.cpp"
"../../dependencies/imgui/imgui_widgets.cpp"
)

target_include_directories(imguiImpl PUBLIC "../../dependencies/imgui/")

target_link_libraries(imguiImpl PRIVATE
	EcdCommon
	EcdGui
)
