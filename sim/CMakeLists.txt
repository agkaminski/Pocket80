cmake_minimum_required(VERSION 3.20)
project(pocket80-sim C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

option(SIM_APP "Build the graphical application" ON)
option(SIM_TESTS "Build the tests" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(pocket80 STATIC
	core/board.cpp
	core/cpu.c
	core/ctc.cpp
	core/i2c_eeprom.cpp
	core/keyboard.cpp
	core/loader.cpp
	core/pio.cpp
	core/rom.cpp
	core/sio.cpp
	core/uart_peer.cpp
	host/pty.cpp
)
target_include_directories(pocket80 PUBLIC core host)
target_include_directories(pocket80 SYSTEM PUBLIC third_party/chips)
target_compile_options(pocket80 PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
target_compile_definitions(pocket80 PRIVATE _GNU_SOURCE)

add_executable(pocket80-cli cli/main.cpp)
target_link_libraries(pocket80-cli PRIVATE pocket80)
target_compile_options(pocket80-cli PRIVATE -Wall -Wextra)

if(SIM_APP)
	add_subdirectory(app)
endif()

if(SIM_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()
