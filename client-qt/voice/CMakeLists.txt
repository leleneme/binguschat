# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

# The voice engine: a C++ library over LiveKit's prebuilt libwebrtc, behind a C API.
# Core links binguschat::voice.

cmake_minimum_required(VERSION 3.31)

if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Windows)$" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    message(FATAL_ERROR
        "The voice engine builds on Linux and Windows x86-64 only "
        "(found ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}). "
        "Configure with -DBINGUSCHAT_BUILD_VOICE=OFF.")
endif()

include(FetchContent)

if(WIN32)
    set(webrtc_archive webrtc-win-x64-release.zip)
    set(webrtc_hash 862403fcb248c7d8803487e4c22b8821c6130e89100cb9c69be95ef45ff46146)
else()
    set(webrtc_archive webrtc-linux-x64-release.zip)
    set(webrtc_hash 2ece73b9a72a2cacd73d0c62ac3a414e202f37885c3c8f49dddb43c1443ac0bd)

    # libwebrtc's audio device modules ask X11 whether a key is down, to tell typing from speech.
    find_package(X11 REQUIRED)
endif()

FetchContent_Declare(libwebrtc
    URL "https://github.com/livekit/rust-sdks/releases/download/webrtc-a545de4/${webrtc_archive}"
    URL_HASH "SHA256=${webrtc_hash}"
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

set(engine_sources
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

# On Windows the engine is a DLL: libwebrtc is built with the static C runtime (/MT) and Qt with the DLL
# one (/MD), which one executable cannot mix. Only the C API crosses, and each side frees what it
# allocates.
if(WIN32)
    set(engine binguschat_voice)
    add_library(binguschat_voice SHARED ${engine_sources})
else()
    set(engine binguschat_voice_objects)
    add_library(binguschat_voice_objects STATIC ${engine_sources})
endif()

if(WIN32)
    set(hardware_video_default OFF)
else()
    set(hardware_video_default ON)
endif()

option(BINGUSCHAT_HARDWARE_VIDEO "Encode the shared screen on the GPU, through the system's FFmpeg; Linux only"
    ${hardware_video_default})

# FFmpeg's users are a library of their own: the engine's object is linked with libwebrtc's cut-down
# FFmpeg, which its calls would bind to.
if(BINGUSCHAT_HARDWARE_VIDEO)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(ffmpeg REQUIRED IMPORTED_TARGET GLOBAL libavcodec libavutil)

    add_library(binguschat_hardware_video STATIC src/hardware_encoder.cpp)
    target_include_directories(binguschat_hardware_video PRIVATE include)
    target_link_libraries(binguschat_hardware_video PRIVATE binguschat::options PUBLIC PkgConfig::ffmpeg)

    target_compile_definitions(${engine} PRIVATE BINGUSCHAT_HARDWARE_VIDEO)
endif()

set_target_properties(${engine} PROPERTIES CXX_STANDARD 20)
target_include_directories(${engine}
    PUBLIC include
    PRIVATE src)

# The Linux archive is built against Chromium's libc++ (std::__Cr), so these sources are too: no
# standard library type may cross the C API. The Windows one uses Microsoft's.
if(NOT WIN32)
    target_compile_options(${engine} PRIVATE -nostdinc++ -fno-exceptions)
    target_include_directories(${engine} SYSTEM PRIVATE
        "${webrtc}/include/third_party/libc++/src/include"
        "${webrtc}/include/third_party/libc++abi/src/include"
        "${webrtc}/include/buildtools/third_party/libc++")
endif()

target_include_directories(${engine} SYSTEM PRIVATE
    "${webrtc}/include"
    "${webrtc}/include/third_party/abseil-cpp"
    "${webrtc}/include/third_party/libyuv/include")
target_compile_definitions(${engine} PRIVATE ${webrtc_defines})
target_link_libraries(${engine} PRIVATE binguschat_rnnoise binguschat::options)

if(WIN32)
    set_target_properties(binguschat_voice binguschat_rnnoise PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreaded)
    target_compile_options(binguschat_voice PRIVATE /EHs-c-)

    # The DLL exports the functions of the C API and nothing else.
    set(header "${CMAKE_CURRENT_SOURCE_DIR}/include/binguschat_voice.h")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${header}")
    file(READ "${header}" functions)
    string(REGEX MATCHALL "bv_[a-z0-9_]+\\(" functions "${functions}")
    list(TRANSFORM functions REPLACE "\\($" "")
    list(REMOVE_DUPLICATES functions)
    list(JOIN functions "\n    " functions)
    file(CONFIGURE OUTPUT binguschat_voice.def CONTENT "EXPORTS\n    ${functions}\n" @ONLY)
    target_sources(binguschat_voice PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/binguschat_voice.def")

    # Microsoft's static runtime comes without its PDBs (4099).
    target_link_options(binguschat_voice PRIVATE /ignore:4099)
    target_link_libraries(binguschat_voice PRIVATE
        "${webrtc}/lib/webrtc.lib"
        msdmo wmcodecdspuuid dmoguids crypt32 iphlpapi ole32 oleaut32 secur32 winmm ws2_32 strmiids d3d11
        gdi32 dxgi dwmapi shcore user32 advapi32 shell32)

    add_library(binguschat::voice ALIAS binguschat_voice)

    return()
endif()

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
