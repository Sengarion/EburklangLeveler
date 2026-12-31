# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only

include(Catch)
file(GLOB EBURKLANGLEVELER_PLUGIN_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
add_executable(EburklangLevelerPluginTests ${EBURKLANGLEVELER_PLUGIN_TEST_SOURCES})

# The plugin's own code, with its definitions and include paths.
target_link_libraries(EburklangLevelerPluginTests PRIVATE EburklangLeveler Catch2::Catch2WithMain)
target_compile_definitions(EburklangLevelerPluginTests PRIVATE $<TARGET_PROPERTY:EburklangLeveler,COMPILE_DEFINITIONS>
    EBURKLANGLEVELER_LEGACY_STATES="${CMAKE_CURRENT_SOURCE_DIR}/legacy")
target_include_directories(EburklangLevelerPluginTests PRIVATE $<TARGET_PROPERTY:EburklangLeveler,INCLUDE_DIRECTORIES>)
if (WIN32) # models hold 120 kB of tables; tests put several on the stack, which is only 1 MB there
    target_link_options(EburklangLevelerPluginTests PRIVATE /STACK:8388608)
endif()
catch_discover_tests(EburklangLevelerPluginTests)

# The wrapper must report a state it couldn't load. The validator also exits with 0 on warnings, so ask for
# the word itself.
find_program(CLAP_VALIDATOR_EXECUTABLE clap-validator HINTS "$ENV{HOME}/.local/bin")
if (APPLE AND CLAP_VALIDATOR_EXECUTABLE)
    add_test(NAME "CLAP rejects random state"
        COMMAND "${CLAP_VALIDATOR_EXECUTABLE}" validate --json -t "^state-invalid-random$"
                "$<TARGET_BUNDLE_DIR:EburklangLeveler_CLAP>")
    set_tests_properties("CLAP rejects random state" PROPERTIES
        PASS_REGULAR_EXPRESSION [=["code"[ ]*:[ ]*"success"]=])
endif()
