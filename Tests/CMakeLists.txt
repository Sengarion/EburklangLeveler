# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only

include(Catch)
file(GLOB LUSTRELEVELER_DSP_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/dsp/*.cpp")
add_executable(LustreLevelerDSPTests ${LUSTRELEVELER_DSP_TEST_SOURCES})
target_link_libraries(LustreLevelerDSPTests PRIVATE LustreLevelerDSP Catch2::Catch2WithMain)
catch_discover_tests(LustreLevelerDSPTests)
