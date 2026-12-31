# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only

include(Catch)
file(GLOB LUSTRELEVELER_DSP_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/dsp/*.cpp")
add_executable(LustreLevelerDSPTests ${LUSTRELEVELER_DSP_TEST_SOURCES})
target_link_libraries(LustreLevelerDSPTests PRIVATE LustreLevelerDSP Catch2::Catch2WithMain)
if (WIN32) # models hold 120 kB of tables; tests put several on the stack, which is only 1 MB there
    target_link_options(LustreLevelerDSPTests PRIVATE /STACK:8388608)
endif()
catch_discover_tests(LustreLevelerDSPTests)
