include(FetchContent)

# SDL3 from the system if available, otherwise built from sources
find_package(SDL3 3.2 QUIET CONFIG)
if(NOT SDL3_FOUND)
	message(STATUS "SDL3 not found in the system, building from sources")
	set(SDL_SHARED OFF CACHE BOOL "" FORCE)
	set(SDL_STATIC ON CACHE BOOL "" FORCE)
	foreach(opt SDL_TEST_LIBRARY SDL_CAMERA SDL_GPU SDL_HAPTIC SDL_JOYSTICK SDL_SENSOR SDL_INSTALL)
		set(${opt} OFF CACHE BOOL "" FORCE)
	endforeach()
	FetchContent_Declare(SDL3
		URL https://github.com/libsdl-org/SDL/releases/download/release-3.2.30/SDL3-3.2.30.tar.gz
		URL_HASH SHA256=4c3b09330d866dc52eb65b66259a6684ad387252ca8c57901b3a2b534eb42e3d
		DOWNLOAD_EXTRACT_TIMESTAMP ON)
	FetchContent_MakeAvailable(SDL3)
endif()

FetchContent_Declare(imgui
	URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.5-docking.tar.gz
	URL_HASH SHA256=c816c20e8c75f3e15ae867350e79925502d1a6a85938bb1a73b8927e5f31f9cb
	DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_MakeAvailable(imgui)

add_library(imgui STATIC
	${imgui_SOURCE_DIR}/imgui.cpp
	${imgui_SOURCE_DIR}/imgui_draw.cpp
	${imgui_SOURCE_DIR}/imgui_tables.cpp
	${imgui_SOURCE_DIR}/imgui_widgets.cpp
	${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
	${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
	${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp
)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${imgui_SOURCE_DIR}/misc/cpp)
target_link_libraries(imgui PUBLIC SDL3::SDL3)

# Fonts shipped with Dear ImGui, embedded in the executable
add_executable(font2c ${imgui_SOURCE_DIR}/misc/fonts/binary_to_compressed_c.cpp)
set(FONTS ${CMAKE_CURRENT_BINARY_DIR}/fonts.h)
add_custom_command(OUTPUT ${FONTS}
	COMMAND font2c -u8 ${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf font_ui > ${FONTS}
	COMMAND font2c -u8 ${imgui_SOURCE_DIR}/misc/fonts/Cousine-Regular.ttf font_mono >> ${FONTS}
	DEPENDS font2c VERBATIM)

add_executable(pocket80-sim
	main.cpp
	app.cpp
	config.cpp
	debugger_view.cpp
	device_view.cpp
	hardware_view.cpp
	terminal.cpp
	${FONTS}
)
target_include_directories(pocket80-sim PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_include_directories(pocket80-sim SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/imgui_club)
target_link_libraries(pocket80-sim PRIVATE pocket80 imgui)
target_compile_options(pocket80-sim PRIVATE -Wall -Wextra)
