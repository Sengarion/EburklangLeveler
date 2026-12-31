# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only

# The plugin and its tests. Built into the build folder and never installed from here.
#
# To build without a download, point CMake at local copies of the same versions:
#   -DFETCHCONTENT_SOURCE_DIR_JUCE=...  -DFETCHCONTENT_SOURCE_DIR_CLAP-JUCE-EXTENSIONS=...
include(FetchContent)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.5
    GIT_SHALLOW TRUE)
FetchContent_Declare(clap-juce-extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG 7adee3a1bd4684d4caa5601100e364abccff4b4d
    GIT_SUBMODULES_RECURSE TRUE)
FetchContent_MakeAvailable(JUCE clap-juce-extensions)
include(cmake/LustreClapState.cmake)

# Name, codes and IDs are PROVISIONAL. Hosts find the plugin by them, so they can't change any more after
# the first real session.
juce_add_plugin(LustreLeveler
    PRODUCT_NAME "Lustre Leveler"
    COMPANY_NAME "Holtackers Audio"
    PLUGIN_MANUFACTURER_CODE Hlta
    PLUGIN_CODE Llev
    BUNDLE_ID ch.holtackers.lustreleveler
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx Dynamics
    COPY_PLUGIN_AFTER_BUILD FALSE)

clap_juce_extensions_plugin(TARGET LustreLeveler
    CLAP_ID "ch.holtackers.lustreleveler"
    CLAP_FEATURES audio-effect compressor stereo mono
    CLAP_PROCESS_EVENTS_RESOLUTION_SAMPLES 16
    CLAP_USE_JUCE_PARAMETER_RANGES DISCRETE
    DO_COPY FALSE)

if (APPLE)
    # A signature for this Mac only. JUCE signs the VST3 too, but writes its moduleinfo.json afterwards.
    foreach (format VST3 CLAP)
        add_custom_command(TARGET LustreLeveler_${format} POST_BUILD
            COMMAND xcrun codesign --force --sign - "$<TARGET_BUNDLE_DIR:LustreLeveler_${format}>"
            VERBATIM)
    endforeach()
endif()

target_sources(LustreLeveler PRIVATE Source/PluginEditor.cpp Source/PluginProcessor.cpp)
target_include_directories(LustreLeveler PUBLIC Source)
target_compile_definitions(LustreLeveler
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(LustreLeveler
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if (APPLE)
    target_link_libraries(LustreLeveler PUBLIC juce::juce_recommended_lto_flags)
endif()

if (LUSTRELEVELER_BUILD_TESTS)
    add_subdirectory(Tests/plugin)
endif()
