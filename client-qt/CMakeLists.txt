# Copyright (c) 2026 leleneme
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

cmake_minimum_required(VERSION 3.31)

project(binguschat_client
    VERSION 0.1.0
    DESCRIPTION "BingusChat desktop client and shared core"
    LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(BinguschatOptions)

# The core never depends on Qt; it builds and tests on machines without Qt installed.
option(BINGUSCHAT_BUILD_UI "Build the Qt desktop application" ON)
option(BINGUSCHAT_BUILD_TESTS "Build the test suites" ON)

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
        SYMBOLIC)
endif()

add_subdirectory(core)

if(BINGUSCHAT_BUILD_UI)
    add_subdirectory(ui)
endif()
