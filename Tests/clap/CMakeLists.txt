# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only

# Loads the finished CLAP file as a host does, so the wrapper is tested too. No JUCE on this side.
include(Catch)
add_executable(EburklangLevelerClapTests AutomationTests.cpp)
add_dependencies(EburklangLevelerClapTests EburklangLeveler_CLAP)
get_target_property(clap_headers clap-core INTERFACE_INCLUDE_DIRECTORIES)
target_include_directories(EburklangLevelerClapTests SYSTEM PRIVATE ${clap_headers})
target_link_libraries(EburklangLevelerClapTests PRIVATE EburklangLevelerDSP Catch2::Catch2WithMain ${CMAKE_DL_LIBS})
target_compile_definitions(EburklangLevelerClapTests PRIVATE
    EBURKLANGLEVELER_CLAP_FILE="$<TARGET_FILE:EburklangLeveler_CLAP>")
catch_discover_tests(EburklangLevelerClapTests)
