# Copyright (c) 2026 leleneme
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

cmake_minimum_required(VERSION 3.31)

project(binguschat_core
    VERSION 0.1.0
    DESCRIPTION "Binguschat client core: protocol, state and threads; no Qt"
    LANGUAGES C CXX)

# Also builds on its own (cmake -S core), for platforms and CI jobs without Qt.
if(PROJECT_IS_TOP_LEVEL)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../cmake")
    include(BinguschatOptions)
    option(BINGUSCHAT_BUILD_TESTS "Build the test suites" ON)

    if(BINGUSCHAT_BUILD_TESTS)
        enable_testing()
    endif()
endif()

find_package(Threads REQUIRED)

include(FetchContent)

# Dependencies are pinned by archive hash, so a changed upstream tag cannot change what we build.

# libcurl: HTTP and WebSockets. Built static with only what we use. TLS comes from the platform:
# the system OpenSSL on Linux, Schannel (and the Windows certificate store) on Windows.
# HTTP/2 (nghttp2) and response compression are not enabled yet.
FetchContent_Declare(curl
    URL https://github.com/curl/curl/releases/download/curl-8_23_0/curl-8.23.0.tar.xz
    URL_HASH SHA256=8dadd7d2536a314f982ad05a651b713f426bf7d02cc2c76cffb9796f2218e6c5
    SYSTEM
    EXCLUDE_FROM_ALL)

set(BINGUSCHAT_CURL_SETTINGS
    BUILD_CURL_EXE=OFF
    BUILD_SHARED_LIBS=OFF
    BUILD_STATIC_LIBS=ON
    BUILD_TESTING=OFF
    BUILD_EXAMPLES=OFF
    BUILD_LIBCURL_DOCS=OFF
    BUILD_MISC_DOCS=OFF
    ENABLE_CURL_MANUAL=OFF
    CURL_DISABLE_INSTALL=ON
    CURL_DISABLE_WEBSOCKETS=OFF
    CURL_DISABLE_COOKIES=ON
    CURL_DISABLE_NETRC=ON
    CURL_DISABLE_ALTSVC=ON
    CURL_USE_LIBPSL=OFF
    CURL_USE_LIBSSH2=OFF
    CURL_USE_LIBSSH=OFF
    USE_LIBIDN2=OFF
    USE_NGHTTP2=OFF
    CURL_ZLIB=OFF
    CURL_BROTLI=OFF
    CURL_ZSTD=OFF
    ENABLE_THREADED_RESOLVER=ON)

if(WIN32)
    list(APPEND BINGUSCHAT_CURL_SETTINGS CURL_USE_SCHANNEL=ON CURL_USE_OPENSSL=OFF)
else()
    list(APPEND BINGUSCHAT_CURL_SETTINGS CURL_USE_OPENSSL=ON)
endif()

# Only HTTP(S) and WebSockets. curl has no single switch for this any more (HTTP_ONLY is gone), and
# a protocol left on can pull in system libraries such as OpenLDAP.
foreach(protocol DICT FILE FTP GOPHER IMAP IPFS LDAP LDAPS MQTT POP3 RTSP SMTP TELNET TFTP)
    list(APPEND BINGUSCHAT_CURL_SETTINGS CURL_DISABLE_${protocol}=ON)
endforeach()

foreach(setting IN LISTS BINGUSCHAT_CURL_SETTINGS)
    string(REPLACE "=" ";" pair "${setting}")
    list(GET pair 0 name)
    list(GET pair 1 value)
    set(${name} ${value} CACHE BOOL "Set by Binguschat for the bundled libcurl" FORCE)
endforeach()

# Glaze: JSON to and from plain structs, with errors as values. Header-only.
FetchContent_Declare(glaze
    URL https://github.com/stephenberry/glaze/archive/refs/tags/v9.1.0.tar.gz
    URL_HASH SHA256=55f8a675397c505f9bee6c160e1c26b0085868f185d04d7a7727531fdbff4bd4
    SYSTEM
    EXCLUDE_FROM_ALL)

set(glaze_INSTALL OFF CACHE BOOL "" FORCE)

# SQLite: the local database (settings, sessions, cache). The official amalgamation, one C file,
# built here with the compile-time options SQLite recommends for applications.
FetchContent_Declare(sqlite
    URL https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip
    URL_HASH SHA256=0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9
    EXCLUDE_FROM_ALL)

FetchContent_MakeAvailable(curl glaze sqlite)

add_library(binguschat_sqlite STATIC "${sqlite_SOURCE_DIR}/sqlite3.c")
add_library(SQLite::SQLite3 ALIAS binguschat_sqlite)

target_include_directories(binguschat_sqlite SYSTEM PUBLIC "${sqlite_SOURCE_DIR}")

# One connection per thread: no need for SQLite's own connection mutexes. No extensions are loaded.
target_compile_definitions(binguschat_sqlite PRIVATE
    SQLITE_THREADSAFE=2
    SQLITE_DQS=0
    SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
    SQLITE_LIKE_DOESNT_MATCH_BLOBS
    SQLITE_MAX_EXPR_DEPTH=0
    SQLITE_OMIT_DEPRECATED
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_OMIT_SHARED_CACHE
    SQLITE_USE_ALLOCA
    SQLITE_STRICT_SUBTYPE=1)

target_link_libraries(binguschat_sqlite PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

add_library(binguschat_core
    src/core.cpp
    src/debug_log.cpp
    src/coordinator.cpp
    src/coordinator_guilds.cpp
    src/coordinator_polls.cpp
    src/coordinator_profiles.cpp
    src/coordinator_live.cpp
    src/coordinator_account.cpp
    src/coordinator_manage.cpp
    src/coordinator_messages.cpp
    src/coordinator_pins.cpp
    src/coordinator_search.cpp
    src/coordinator_voice.cpp
    src/coordinator_presence.cpp
    src/coordinator_typing.cpp
    src/poll_ranking.cpp
    src/coordinator_upkeep.cpp
    src/cache.cpp
    src/downloads.cpp
    src/outgoing_queue.cpp
    src/fatal.cpp
    src/paths.cpp
    src/net/api.cpp
    src/net/curl.cpp
    src/net/http.cpp
    src/net/http_client.cpp
    src/net/guild_socket.cpp
    src/net/origin.cpp
    src/net/protocol.cpp
    src/net/timestamp.cpp
    src/storage/schema.cpp
    src/storage/sqlite.cpp
    src/storage/storage.cpp
    src/storage/store.cpp)
add_library(binguschat::core ALIAS binguschat_core)

target_include_directories(binguschat_core
    PUBLIC include
    PRIVATE src)

target_link_libraries(binguschat_core
    PUBLIC Threads::Threads
    PRIVATE CURL::libcurl_static glaze::glaze SQLite::SQLite3 binguschat::options)

if(WIN32)
    target_link_libraries(binguschat_core PRIVATE shell32 ole32)
endif()

# Without the voice engine, voice commands are answered with an error (voice_unsupported).
if(BINGUSCHAT_BUILD_VOICE)
    target_sources(binguschat_core PRIVATE src/voice_engine.cpp)
    target_link_libraries(binguschat_core PRIVATE binguschat::voice)
else()
    target_sources(binguschat_core PRIVATE src/voice_engine_stub.cpp)
endif()

# Development aid: drives the core from a terminal against real servers (see dev/README.md).
option(BINGUSCHAT_BUILD_TOOLS "Build the core's command-line tools" ON)

if(BINGUSCHAT_BUILD_TOOLS)
    add_executable(binguschat_cli tools/cli.cpp)
    set_target_properties(binguschat_cli PROPERTIES OUTPUT_NAME binguschat-cli)
    target_link_libraries(binguschat_cli PRIVATE binguschat::core binguschat::options)
endif()

if(BINGUSCHAT_BUILD_TESTS)
    add_subdirectory(tests)
endif()
