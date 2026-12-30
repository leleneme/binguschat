# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

# The voice engine: a static C++ library over LiveKit's prebuilt libwebrtc, behind a C API.
# Core links binguschat::voice.

cmake_minimum_required(VERSION 3.31)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    message(FATAL_ERROR
        "The voice engine builds on Linux x86-64 only so far "
        "(found ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}). "
        "Configure with -DBINGUSCHAT_BUILD_VOICE=OFF.")
endif()

include(FetchContent)

# libwebrtc's audio device modules ask X11 whether a key is down, to tell typing from speech.
find_package(X11 REQUIRED)

FetchContent_Declare(libwebrtc
    URL https://github.com/livekit/rust-sdks/releases/download/webrtc-a545de4/webrtc-linux-x64-release.zip
    URL_HASH SHA256=2ece73b9a72a2cacd73d0c62ac3a414e202f37885c3c8f49dddb43c1443ac0bd
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL)

FetchContent_MakeAvailable(libwebrtc)

set(webrtc "${libwebrtc_SOURCE_DIR}")

# The defines the archive was built with; several change the layout of types in its headers.
file(STRINGS "${webrtc}/webrtc.ninja" webrtc_defines LIMIT_COUNT 1 REGEX "^defines = ")
string(REGEX MATCHALL "-D[A-Za-z0-9_]+(=[^ ]+)?" webrtc_defines "${webrtc_defines}")
list(TRANSFORM webrtc_defines REPLACE "^-D" "")
# _FORTIFY_SOURCE is for our own build type to decide; the other is a quoted string nothing reads.
list(FILTER webrtc_defines EXCLUDE REGEX "^(_FORTIFY_SOURCE|CR_CLANG_REVISION)=")

if(NOT webrtc_defines)
    message(FATAL_ERROR "No defines found in ${webrtc}/webrtc.ninja")
endif()

# RNNoise, with a lower limit for its gains that the low suppression level uses. The source folder is
# named after the patch, so changing the patch applies it to fresh sources.
find_package(Git REQUIRED)

set(rnnoise_patch "${CMAKE_CURRENT_SOURCE_DIR}/patches/rnnoise-gain-floor.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${rnnoise_patch}")
file(SHA256 "${rnnoise_patch}" rnnoise_patch_hash)
string(SUBSTRING "${rnnoise_patch_hash}" 0 12 rnnoise_patch_hash)

# git apply skips files that a surrounding repository does not cover, so it must not find ours.
FetchContent_Declare(rnnoise
    URL https://github.com/xiph/rnnoise/releases/download/v0.2/rnnoise-0.2.tar.gz
    URL_HASH SHA256=90fce4b00b9ff24c08dbfe31b82ffd43bae383d85c5535676d28b0a2b11c0d37
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${FETCHCONTENT_BASE_DIR}/rnnoise-${rnnoise_patch_hash}"
    PATCH_COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${FETCHCONTENT_BASE_DIR}"
        "${GIT_EXECUTABLE}" apply "${rnnoise_patch}")

FetchContent_MakeAvailable(rnnoise)

set(rnnoise_sources
    denoise rnn pitch kiss_fft celt_lpc nnet nnet_default parse_lpcnet_weights rnnoise_data rnnoise_tables)
list(TRANSFORM rnnoise_sources REPLACE "(.+)" "${rnnoise_SOURCE_DIR}/src/\\1.c")

# Optimized even in debug builds, so the microphone keeps up.
add_library(binguschat_rnnoise STATIC ${rnnoise_sources})
target_include_directories(binguschat_rnnoise SYSTEM
    PUBLIC "${rnnoise_SOURCE_DIR}/include"
    PRIVATE "${rnnoise_SOURCE_DIR}/src")
target_compile_options(binguschat_rnnoise PRIVATE -O2 -g0 -w)

add_library(binguschat_voice_objects STATIC
    src/audio_device.cpp
    src/c_api.cpp
    src/capture_processor.cpp
    src/connection.cpp
    src/connection_video.cpp
    src/engine.cpp
    src/h264_screen_encoder.cpp
    src/log.cpp
    src/microphone_check.cpp
    src/screen_audio.cpp
    src/software_encoder.cpp
    src/video_codecs.cpp
    src/video_sink.cpp
    src/video_source.cpp)

option(BINGUSCHAT_HARDWARE_VIDEO "Encode the shared screen on the GPU, through the system's FFmpeg" ON)

# FFmpeg's users are a library of their own: the engine's object is linked with libwebrtc's cut-down
# FFmpeg, which its calls would bind to.
if(BINGUSCHAT_HARDWARE_VIDEO)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(ffmpeg REQUIRED IMPORTED_TARGET GLOBAL libavcodec libavutil)

    add_library(binguschat_hardware_video STATIC src/hardware_encoder.cpp)
    target_include_directories(binguschat_hardware_video PRIVATE include)
    target_link_libraries(binguschat_hardware_video PRIVATE binguschat::options PUBLIC PkgConfig::ffmpeg)

    target_compile_definitions(binguschat_voice_objects PRIVATE BINGUSCHAT_HARDWARE_VIDEO)
endif()

# The archive is built against Chromium's libc++ (std::__Cr), so these sources are too: no standard
# library type may cross the C API.
set_target_properties(binguschat_voice_objects PROPERTIES CXX_STANDARD 20)
target_compile_options(binguschat_voice_objects PRIVATE -nostdinc++ -fno-exceptions)
target_include_directories(binguschat_voice_objects
    PUBLIC include
    PRIVATE src)
target_include_directories(binguschat_voice_objects SYSTEM PRIVATE
    "${webrtc}/include/third_party/libc++/src/include"
    "${webrtc}/include/third_party/libc++abi/src/include"
    "${webrtc}/include/buildtools/third_party/libc++"
    "${webrtc}/include"
    "${webrtc}/include/third_party/abseil-cpp"
    "${webrtc}/include/third_party/libyuv/include")
target_compile_definitions(binguschat_voice_objects PRIVATE ${webrtc_defines})
target_link_libraries(binguschat_voice_objects PRIVATE binguschat_rnnoise binguschat::options)

# libwebrtc brings its own libc++abi, operator new and parts of BoringSSL under the names libstdc++
# and OpenSSL use; in one executable those would replace theirs. The engine and what it uses of the
# archive are linked into one object whose only global symbols are the C API's.
set(isolated "${CMAKE_CURRENT_BINARY_DIR}/libbinguschat_voice.a")

add_custom_command(
    OUTPUT "${isolated}"
    COMMAND "${CMAKE_COMMAND}"
        "-DOBJECTS=$<TARGET_FILE:binguschat_voice_objects>"
        "-DLIBRARIES=$<TARGET_FILE:binguschat_rnnoise>;${webrtc}/lib/libwebrtc.a"
        "-DHEADER=${CMAKE_CURRENT_SOURCE_DIR}/include/binguschat_voice.h"
        "-DOUTPUT=${isolated}"
        "-DLINKER=${CMAKE_LINKER}"
        "-DOBJCOPY=${CMAKE_OBJCOPY}"
        "-DAR=${CMAKE_AR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IsolateSymbols.cmake"
    DEPENDS binguschat_voice_objects binguschat_rnnoise
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IsolateSymbols.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/binguschat_voice.h"
    COMMENT "Linking the voice engine and hiding its internal symbols"
    VERBATIM)

add_custom_target(binguschat_voice_isolate ALL DEPENDS "${isolated}")

add_library(binguschat_voice STATIC IMPORTED GLOBAL)
set_target_properties(binguschat_voice PROPERTIES IMPORTED_LOCATION "${isolated}")
add_dependencies(binguschat_voice binguschat_voice_isolate)
target_include_directories(binguschat_voice INTERFACE include)
target_link_libraries(binguschat_voice INTERFACE X11::X11 ${CMAKE_DL_LIBS} m rt pthread)

if(BINGUSCHAT_HARDWARE_VIDEO)
    target_link_libraries(binguschat_voice INTERFACE binguschat_hardware_video)
endif()

add_library(binguschat::voice ALIAS binguschat_voice)
