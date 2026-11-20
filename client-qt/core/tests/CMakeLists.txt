# Copyright (c) 2026 leleneme
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

include(FetchContent)

# Pinned by archive hash, so a changed upstream tag cannot change what we build.
FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
    URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
    SYSTEM
    EXCLUDE_FROM_ALL)

set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)

# A small HTTP server to test the network layer against, in-process and on loopback.
FetchContent_Declare(httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.66.0.tar.gz
    URL_HASH SHA256=537a77cdb96d3b4ad64d0b7103971de52eac75cd4ee03a2fdb84417b0d742459
    SYSTEM
    EXCLUDE_FROM_ALL)

foreach(feature OPENSSL MBEDTLS WOLFSSL ZLIB BROTLI ZSTD)
    set(HTTPLIB_USE_${feature}_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
endforeach()

set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(doctest httplib)

add_executable(binguschat_core_tests
    main.cpp
    queue_tests.cpp
    actor_tests.cpp
    core_tests.cpp
    json_tests.cpp
    http_tests.cpp
    api_tests.cpp
    auth_tests.cpp
    origin_tests.cpp
    storage_tests.cpp
    poll_tests.cpp
    debug_tests.cpp
    test_server.cpp
    test_server.hpp)

# The network layer is internal to the core; its tests reach into src/.
target_include_directories(binguschat_core_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)

target_link_libraries(binguschat_core_tests
    PRIVATE binguschat::core binguschat::options doctest::doctest glaze::glaze httplib::httplib)

# doctest 2.4.12 includes <ciso646> under Clang, which libstdc++ 16 deprecates with a #warning.
# Only #warning directives are silenced, only here; every real diagnostic is still an error.
target_compile_options(binguschat_core_tests PRIVATE $<$<CXX_COMPILER_ID:Clang>:-Wno-\#warnings>)

include("${doctest_SOURCE_DIR}/scripts/cmake/doctest.cmake")
doctest_discover_tests(binguschat_core_tests)
