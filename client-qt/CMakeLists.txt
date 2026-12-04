# Copyright (c) 2026 leleneme
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

cmake_minimum_required(VERSION 3.31)

project(binguschat_client
    VERSION 0.1.0
    DESCRIPTION "Binguschat desktop client and shared core"
    LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(BinguschatOptions)

find_program(BINGUSCHAT_CCACHE ccache)

if(BINGUSCHAT_CCACHE)
    set(CMAKE_C_COMPILER_LAUNCHER "${BINGUSCHAT_CCACHE}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${BINGUSCHAT_CCACHE}")
endif()

# Thin archives: a static library refers to its object files instead of holding copies of them.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    foreach(language C CXX)
        set(CMAKE_${language}_ARCHIVE_CREATE "<CMAKE_AR> qcTS <TARGET> <LINK_FLAGS> <OBJECTS>")
        set(CMAKE_${language}_ARCHIVE_APPEND "<CMAKE_AR> qTS <TARGET> <LINK_FLAGS> <OBJECTS>")
        set(CMAKE_${language}_ARCHIVE_FINISH "<CMAKE_RANLIB> <TARGET>")
    endforeach()
endif()

# No C++ modules: without this, CMake preprocesses every file to scan for them and keeps the output.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# Compressed debug information, for our code and the dependencies alike. Not for clang-cl, which
# writes PDBs.
include(CheckCompilerFlag)
include(CheckLinkerFlag)

if(BINGUSCHAT_MSVC_FRONTEND)
    set(binguschat_compressions "")
else()
    set(binguschat_compressions -gz=zstd -gz)
endif()

foreach(compression IN LISTS binguschat_compressions)
    string(MAKE_C_IDENTIFIER "BINGUSCHAT_HAS${compression}" compression_variable)
    check_compiler_flag(CXX ${compression} ${compression_variable}_CXX)
    check_linker_flag(CXX ${compression} ${compression_variable}_LINK)

    if(${compression_variable}_CXX AND ${compression_variable}_LINK)
        add_compile_options(${compression})
        add_link_options(${compression})
        break()
    endif()
endforeach()

# The core never depends on Qt; it builds and tests on machines without Qt installed.
option(BINGUSCHAT_BUILD_UI "Build the Qt desktop application" ON)
option(BINGUSCHAT_BUILD_TESTS "Build the test suites" ON)

# The voice engine needs Rust and a libwebrtc archive, which only Linux and Windows x86-64 have; on
# Linux also clang 21 or newer, and on Windows an MSVC-compatible toolchain (clang-cl).
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$" AND
    (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (WIN32 AND MSVC)))
    set(binguschat_voice_default ON)
else()
    set(binguschat_voice_default OFF)
endif()

option(BINGUSCHAT_BUILD_VOICE "Build the voice engine (Rust crate and libwebrtc)" ${binguschat_voice_default})

if(BINGUSCHAT_BUILD_TESTS)
    enable_testing()
endif()

# Editors and clangd look for compile_commands.json at the project root: link it to this build's copy.
# The most recently configured preset wins.
option(BINGUSCHAT_LINK_COMPILE_COMMANDS "Link compile_commands.json from the build into client-qt/" ON)

if(BINGUSCHAT_LINK_COMPILE_COMMANDS)
    file(CREATE_LINK
        "${CMAKE_BINARY_DIR}/compile_commands.json"
        "${CMAKE_SOURCE_DIR}/compile_commands.json"
        SYMBOLIC COPY_ON_ERROR)
endif()

add_subdirectory(core)

if(BINGUSCHAT_BUILD_VOICE)
    add_subdirectory(voice)
endif()

if(BINGUSCHAT_BUILD_UI)
    add_subdirectory(ui)
endif()
