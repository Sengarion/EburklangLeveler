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
include(cmake/EburklangClapState.cmake)

# Codes and IDs are FINAL since version 0.1.0 and keep the plugin's former name, Lustre Leveler. Hosts find the
# plugin in saved projects by them: never change them. See docs/BRAND_MIGRATION.md.
juce_add_plugin(EburklangLeveler
    PRODUCT_NAME "Eburklang Leveler"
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

clap_juce_extensions_plugin(TARGET EburklangLeveler
    CLAP_ID "ch.holtackers.lustreleveler"
    CLAP_FEATURES audio-effect compressor stereo mono
    CLAP_PROCESS_EVENTS_RESOLUTION_SAMPLES 1
    CLAP_USE_JUCE_PARAMETER_RANGES DISCRETE
    DO_COPY FALSE)

if (APPLE)
    # A signature for this Mac only. JUCE signs the VST3 too, but writes its moduleinfo.json afterwards.
    foreach (format VST3 CLAP)
        add_custom_command(TARGET EburklangLeveler_${format} POST_BUILD
            COMMAND xcrun codesign --force --sign - "$<TARGET_BUNDLE_DIR:EburklangLeveler_${format}>"
            VERBATIM)
    endforeach()
endif()

target_sources(EburklangLeveler PRIVATE Source/AnalysisDrawer.cpp Source/Pictures.cpp Source/PluginEditor.cpp Source/PluginProcessor.cpp)

# The interface's pictures, rendered by tools/ui/render_ui.py.
file(GLOB EBURKLANGLEVELER_PICTURES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/ui/*.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/ui/*.png")
juce_add_binary_data(EburklangLevelerPictures
    HEADER_NAME EburklangLevelerPictures.h
    NAMESPACE EburklangLevelerPictures
    SOURCES ${EBURKLANGLEVELER_PICTURES})
target_include_directories(EburklangLeveler PUBLIC Source)
target_compile_definitions(EburklangLeveler
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(EburklangLeveler
    PRIVATE
        EburklangLevelerPictures
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if (APPLE)
    target_link_libraries(EburklangLeveler PUBLIC juce::juce_recommended_lto_flags)
endif()

if (EBURKLANGLEVELER_BUILD_TESTS)
    add_subdirectory(Tests/plugin)
    add_subdirectory(Tests/clap)
endif()
