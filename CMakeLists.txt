# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only

# Eburklang Leveler: the reference model, its tests, the fitting tools, and the plugin (cmake/Plugin.cmake).
cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum macOS version")
project(EburklangLeveler VERSION 0.1.2 LANGUAGES C CXX)

# The DSP uses GNU vector types, which Microsoft's own compiler lacks: use clang-cl on Windows.
if (MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "On Windows, build with clang-cl: -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl")
endif()

# JUCE compiles parts of its WebP code with a pragma that adds AVX2 or SSE4.1 to every function. Before
# Clang 21 the Windows intrinsics header doesn't compile under it (LLVM issue 95133), so C files get that
# header first. JUCE builds its helper tool in a CMake run of its own, which reads the environment.
if (MSVC AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64")
    string(APPEND CMAKE_C_FLAGS " /FIintrin.h")
    set(ENV{CFLAGS} "$ENV{CFLAGS} /FIintrin.h")
endif()

if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # no redistributable needed

option(EBURKLANGLEVELER_BUILD_TESTS "Build the Catch2 tests" ON)
if (WIN32)
    set(EBURKLANGLEVELER_TOOLS_DEFAULT OFF) # tools/fit maps files the POSIX way
else()
    set(EBURKLANGLEVELER_TOOLS_DEFAULT ON)
endif()
option(EBURKLANGLEVELER_BUILD_TOOLS "Build the fitting and measuring tools" ${EBURKLANGLEVELER_TOOLS_DEFAULT})

# No JUCE anywhere here: the DSP must stay usable without it. No -ffast-math either: the non-finite
# checks depend on normal floating-point rules.
add_library(EburklangLevelerDSP INTERFACE)
target_include_directories(EburklangLevelerDSP INTERFACE Source)
target_compile_features(EburklangLevelerDSP INTERFACE cxx_std_20)
if (MSVC) # there -Wall means every warning Clang has
    target_compile_options(EburklangLevelerDSP INTERFACE /W4 -Wshadow -Wconversion)
else()
    target_compile_options(EburklangLevelerDSP INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

if (EBURKLANGLEVELER_BUILD_TOOLS)
    find_package(Threads REQUIRED)
    add_executable(leveler-fit tools/fit/Fit.cpp)
    target_link_libraries(leveler-fit PRIVATE EburklangLevelerDSP Threads::Threads)
    add_executable(leveler-render tools/measurement/Render.cpp)
    target_link_libraries(leveler-render PRIVATE EburklangLevelerDSP Threads::Threads)
    add_executable(leveler-synthetic tools/measurement/Synthetic.cpp)
    target_link_libraries(leveler-synthetic PRIVATE EburklangLevelerDSP Threads::Threads)
    add_executable(leveler-speed tools/measurement/Speed.cpp)
    target_link_libraries(leveler-speed PRIVATE EburklangLevelerDSP)
endif()

if (EBURKLANGLEVELER_BUILD_TESTS)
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
option(EBURKLANGLEVELER_BUILD_PLUGIN "Build the plugin" OFF)

if (EBURKLANGLEVELER_BUILD_PLUGIN)
    include(cmake/Plugin.cmake)
endif()
