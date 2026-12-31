# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only

# Lustre Leveler: the reference model, its tests, the fitting tools, and the plugin (cmake/Plugin.cmake).
cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum macOS version")
project(LustreLeveler VERSION 0.1.0 LANGUAGES C CXX)

if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LUSTRELEVELER_BUILD_TESTS "Build the Catch2 tests" ON)
option(LUSTRELEVELER_BUILD_TOOLS "Build the fitting and measuring tools" ON)

# No JUCE anywhere here: the DSP must stay usable without it. No -ffast-math either: the non-finite
# checks depend on normal floating-point rules.
add_library(LustreLevelerDSP INTERFACE)
target_include_directories(LustreLevelerDSP INTERFACE Source)
target_compile_features(LustreLevelerDSP INTERFACE cxx_std_20)
target_compile_options(LustreLevelerDSP INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)

if (LUSTRELEVELER_BUILD_TOOLS)
    find_package(Threads REQUIRED)
    add_executable(leveler-fit tools/fit/Fit.cpp)
    target_link_libraries(leveler-fit PRIVATE LustreLevelerDSP Threads::Threads)
    add_executable(leveler-render tools/measurement/Render.cpp)
    target_link_libraries(leveler-render PRIVATE LustreLevelerDSP Threads::Threads)
    add_executable(leveler-synthetic tools/measurement/Synthetic.cpp)
    target_link_libraries(leveler-synthetic PRIVATE LustreLevelerDSP Threads::Threads)
    add_executable(leveler-speed tools/measurement/Speed.cpp)
    target_link_libraries(leveler-speed PRIVATE LustreLevelerDSP)
endif()

if (LUSTRELEVELER_BUILD_TESTS)
    include(FetchContent)
    # To build without a download: -DFETCHCONTENT_SOURCE_DIR_CATCH2=<a local copy of v3.16.1>
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.16.1
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(Catch2)
    enable_testing()
    add_subdirectory(Tests)
endif()

# The plugin (VST3, CLAP) is off by default: it needs JUCE.
option(LUSTRELEVELER_BUILD_PLUGIN "Build the plugin" OFF)

if (LUSTRELEVELER_BUILD_PLUGIN)
    include(cmake/Plugin.cmake)
endif()
