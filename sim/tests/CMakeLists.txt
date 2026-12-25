add_executable(sim-tests test_sim.cpp)
target_link_libraries(sim-tests PRIVATE pocket80)
target_compile_options(sim-tests PRIVATE -Wall -Wextra)
add_test(NAME peripherals COMMAND sim-tests)

# Firmware from this repository, built from a copy
find_program(SDCC NAMES sdcc sdcc-sdcc)
if(SDCC)
	add_test(NAME firmware COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/fw/run.sh
		${CMAKE_SOURCE_DIR}/../fw ${CMAKE_CURRENT_BINARY_DIR}/fw $<TARGET_FILE:pocket80-cli>)
	add_test(NAME demo COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/demo/run.sh
		${CMAKE_CURRENT_BINARY_DIR}/demo $<TARGET_FILE:pocket80-cli>)
else()
	message(STATUS "SDCC not found, firmware tests are disabled")
endif()

# Z80 instruction exerciser, takes minutes: ctest -L slow
# The images are GPL, so they are downloaded instead of being a part of the repository
option(SIM_ZEX "Download and run ZEXDOC and ZEXALL" OFF)
if(SIM_ZEX)
	add_executable(zex zex.cpp)
	target_link_libraries(zex PRIVATE pocket80)
	set(ZEX_URL https://raw.githubusercontent.com/superzazu/z80/master/roms)
	file(DOWNLOAD ${ZEX_URL}/zexdoc.cim ${CMAKE_CURRENT_BINARY_DIR}/zexdoc.cim
		EXPECTED_HASH SHA256=10b7c3972ff6765712ed160e5bd8750e4a13642f62b75711e062ef06a7f2f7b5)
	file(DOWNLOAD ${ZEX_URL}/zexall.cim ${CMAKE_CURRENT_BINARY_DIR}/zexall.cim
		EXPECTED_HASH SHA256=af7e5d86146d390a68440fb85668648f14a648602da29a1816d2ef11459411ae)
	foreach(name zexdoc zexall)
		add_test(NAME ${name} COMMAND zex ${CMAKE_CURRENT_BINARY_DIR}/${name}.cim)
		set_tests_properties(${name} PROPERTIES LABELS slow TIMEOUT 3600)
	endforeach()
endif()
