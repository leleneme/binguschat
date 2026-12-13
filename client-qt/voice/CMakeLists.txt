# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

# The voice engine: a Rust crate over the LiveKit SDK and a prebuilt libwebrtc, behind a C API.
# Linux and Windows x86-64 have a libwebrtc archive wired in; configure with
# -DBINGUSCHAT_BUILD_VOICE=OFF elsewhere.

cmake_minimum_required(VERSION 3.31)

if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$" OR NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Windows)$")
    message(FATAL_ERROR
        "The voice engine builds on Linux and Windows x86-64 only so far "
        "(found ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}). "
        "Configure with -DBINGUSCHAT_BUILD_VOICE=OFF.")
endif()

# The Windows libwebrtc is built for the MSVC ABI, so MinGW toolchains cannot link it; use clang-cl.
if(WIN32 AND NOT MSVC)
    message(FATAL_ERROR
        "On Windows the voice engine needs an MSVC-compatible toolchain (clang-cl). "
        "Configure with -DBINGUSCHAT_BUILD_VOICE=OFF to build without it.")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(FetchContent)
include(VoiceToolchain)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    binguschat_voice_require_clang(21)
endif()

FetchContent_Declare(Corrosion
    URL https://github.com/corrosion-rs/corrosion/archive/refs/tags/v0.6.1.tar.gz
    URL_HASH SHA256=e9e95b1ee2bad52681f347993fb1a5af5cce458c5ce8a2636c9e476e4babf8e3
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL)

FetchContent_MakeAvailable(Corrosion)

# LiveKit's prebuilt libwebrtc. The tag is also a constant inside the webrtc-sys-build crate that
# Cargo.lock selects; it is checked below, and a bump changes both.
set(BINGUSCHAT_WEBRTC_TAG webrtc-a545de4)

# On Windows the engine is a DLL: libwebrtc is built with the static C runtime (/MT) and Qt with the
# DLL one (/MD), which one executable cannot mix. The DLL keeps the static runtime inside; only the C
# API crosses, and the engine frees what it allocates.
if(WIN32)
    set(binguschat_voice_crate_type cdylib)
else()
    set(binguschat_voice_crate_type staticlib)
endif()

option(BINGUSCHAT_HARDWARE_VIDEO "Encode and decode H.264 through the GPU with FFmpeg" OFF)

if(BINGUSCHAT_HARDWARE_VIDEO)
    set(binguschat_voice_features FEATURES hardware-video)
endif()

corrosion_import_crate(
    MANIFEST_PATH "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
    CRATES binguschat_voice
    CRATE_TYPES ${binguschat_voice_crate_type}
    ${binguschat_voice_features}
    LOCKED)

# The DLL's link also leaves out timestamps and the build folder (/Brepro, /pdbaltpath), and does not
# complain that Microsoft's static runtime comes without its PDBs (4099).
if(WIN32)
    corrosion_add_target_rustflags(binguschat_voice
        -Ctarget-feature=+crt-static
        -Clink-arg=/Brepro
        -Clink-arg=/pdbaltpath:%_PDB%
        -Clink-arg=/ignore:4099)
endif()

binguschat_voice_check_webrtc_pin(
    "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
    "${BINGUSCHAT_WEBRTC_TAG}")

if(WIN32)
    set(BINGUSCHAT_WEBRTC_ARCHIVE webrtc-win-x64-release.zip)
    set(BINGUSCHAT_WEBRTC_HASH 862403fcb248c7d8803487e4c22b8821c6130e89100cb9c69be95ef45ff46146)
else()
    set(BINGUSCHAT_WEBRTC_ARCHIVE webrtc-linux-x64-release.zip)
    set(BINGUSCHAT_WEBRTC_HASH 2ece73b9a72a2cacd73d0c62ac3a414e202f37885c3c8f49dddb43c1443ac0bd)
endif()

FetchContent_Declare(libwebrtc
    URL https://github.com/livekit/rust-sdks/releases/download/${BINGUSCHAT_WEBRTC_TAG}/${BINGUSCHAT_WEBRTC_ARCHIVE}
    URL_HASH SHA256=${BINGUSCHAT_WEBRTC_HASH}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL)

FetchContent_MakeAvailable(libwebrtc)

# The crate's build script then downloads nothing. Do not set a plain CC or CXX here: without
# them it picks clang itself on Linux, which its C++ glue needs.
corrosion_set_env_vars(binguschat_voice LK_CUSTOM_WEBRTC=${libwebrtc_SOURCE_DIR})

find_program(BINGUSCHAT_SCCACHE sccache)

if(BINGUSCHAT_SCCACHE)
    corrosion_set_env_vars(binguschat_voice RUSTC_WRAPPER=${BINGUSCHAT_SCCACHE})
endif()

# On Windows the DLL exports only the C API, so libwebrtc's BoringSSL has nothing to clash with.
if(WIN32)
    add_library(binguschat_voice_engine INTERFACE)
    target_link_libraries(binguschat_voice_engine INTERFACE binguschat_voice)
else()
    # libwebrtc brings its own BoringSSL (and more) under the names libssl, libcrypto and others use: in
    # one executable they would replace libcurl's OpenSSL. binguschat::voice is the crate's library
    # reduced to the C API's symbols; the crate's own target is not for linking.
    find_program(BINGUSCHAT_VOICE_AWK NAMES awk REQUIRED)

    set(BINGUSCHAT_VOICE_ISOLATED "${CMAKE_CURRENT_BINARY_DIR}/libbinguschat_voice_isolated.a")

    add_custom_command(
        OUTPUT "${BINGUSCHAT_VOICE_ISOLATED}"
        COMMAND "${CMAKE_COMMAND}"
            "-DARCHIVE=$<TARGET_FILE:binguschat_voice-static>"
            "-DHEADER=${CMAKE_CURRENT_SOURCE_DIR}/include/binguschat_voice.h"
            "-DOUTPUT=${BINGUSCHAT_VOICE_ISOLATED}"
            "-DLINKER=${CMAKE_LINKER}"
            "-DNM=${CMAKE_NM}"
            "-DOBJCOPY=${CMAKE_OBJCOPY}"
            "-DAR=${CMAKE_AR}"
            "-DAWK=${BINGUSCHAT_VOICE_AWK}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IsolateSymbols.cmake"
        DEPENDS binguschat_voice-static
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IsolateSymbols.cmake"
            "${CMAKE_CURRENT_SOURCE_DIR}/include/binguschat_voice.h"
        COMMENT "Hiding the voice engine's internal symbols"
        VERBATIM)

    add_custom_target(binguschat_voice_isolate DEPENDS "${BINGUSCHAT_VOICE_ISOLATED}")

    add_library(binguschat_voice_engine STATIC IMPORTED GLOBAL)
    set_target_properties(binguschat_voice_engine PROPERTIES IMPORTED_LOCATION "${BINGUSCHAT_VOICE_ISOLATED}")
    add_dependencies(binguschat_voice_engine binguschat_voice_isolate)

    # Corrosion misses the system libraries the dependency graph needs; check again after bumps.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(BINGUSCHAT_VOICE_SYSTEM REQUIRED IMPORTED_TARGET glib-2.0 gobject-2.0 gio-2.0 xtst libpipewire-0.3)
    target_link_libraries(binguschat_voice_engine INTERFACE PkgConfig::BINGUSCHAT_VOICE_SYSTEM)
endif()

target_include_directories(binguschat_voice_engine INTERFACE include)
add_library(binguschat::voice ALIAS binguschat_voice_engine)

if(BINGUSCHAT_BUILD_TESTS)
    add_executable(binguschat_voice_smoke tests/smoke.cpp)
    target_link_libraries(binguschat_voice_smoke PRIVATE binguschat::voice binguschat::options)
    add_test(NAME voice_smoke COMMAND binguschat_voice_smoke)
    set_tests_properties(voice_smoke PROPERTIES TIMEOUT 60)
endif()
