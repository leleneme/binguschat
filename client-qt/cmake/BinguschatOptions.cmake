# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

# Shared compiler settings for every Binguschat C++ target. Link targets to binguschat::options.
# Included once, from the top level or from a subproject built on its own.

include_guard(GLOBAL)
include(CheckCXXCompilerFlag)

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    message(FATAL_ERROR "Binguschat supports GCC and Clang only (found ${CMAKE_CXX_COMPILER_ID})")
endif()

# clang-cl reports Clang but takes MSVC-style options, and there -Wall means -Weverything.
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(BINGUSCHAT_MSVC_FRONTEND ON)
else()
    set(BINGUSCHAT_MSVC_FRONTEND OFF)
endif()

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The release DLL runtime (/MD), as Qt's DLLs use; the debug one would need debug builds of them. The
# voice engine's DLL keeps libwebrtc's static runtime to itself.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(BINGUSCHAT_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(BINGUSCHAT_HARDENING "Standard library assertions and stack protection" ON)
option(BINGUSCHAT_ASAN "Build with AddressSanitizer (includes LeakSanitizer)" OFF)
option(BINGUSCHAT_UBSAN "Build with UndefinedBehaviorSanitizer" OFF)
option(BINGUSCHAT_TSAN "Build with ThreadSanitizer" OFF)

if(BINGUSCHAT_TSAN AND BINGUSCHAT_ASAN)
    message(FATAL_ERROR "ThreadSanitizer cannot be combined with AddressSanitizer")
endif()

add_library(binguschat_options INTERFACE)
add_library(binguschat::options ALIAS binguschat_options)

if(BINGUSCHAT_MSVC_FRONTEND)
    target_compile_options(binguschat_options INTERFACE /W4)
else()
    target_compile_options(binguschat_options INTERFACE -Wall -Wextra)
endif()

target_compile_options(binguschat_options INTERFACE
    -Wpedantic
    -Wshadow
    -Wconversion
    -Wsign-conversion
    -Wnon-virtual-dtor
    -Wold-style-cast
    -Wcast-align
    -Woverloaded-virtual
    -Wnull-dereference
    -Wdouble-promotion
    -Wformat=2
    -Wimplicit-fallthrough
    -Wmissing-declarations)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(binguschat_options INTERFACE
        -Wduplicated-cond
        -Wduplicated-branches
        -Wlogical-op
        -Wuseless-cast)
endif()

# windows.h, which libcurl's headers bring in, defines min and max as macros unless told not to;
# and the C runtime deprecates standard functions such as getenv in favour of its own.
if(WIN32)
    target_compile_definitions(binguschat_options INTERFACE NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()

if(BINGUSCHAT_WARNINGS_AS_ERRORS)
    target_compile_options(binguschat_options INTERFACE $<IF:$<BOOL:${BINGUSCHAT_MSVC_FRONTEND}>,/WX,-Werror>)
endif()

if(BINGUSCHAT_HARDENING AND BINGUSCHAT_MSVC_FRONTEND)
    target_compile_definitions(binguschat_options INTERFACE _MSVC_STL_HARDENING=1)
    target_compile_options(binguschat_options INTERFACE /GS)
elseif(BINGUSCHAT_HARDENING)
    # Bounds and precondition checks in the standard library; cheap enough to keep in every build.
    target_compile_definitions(binguschat_options INTERFACE _GLIBCXX_ASSERTIONS)

    foreach(flag -fstack-protector-strong -fstack-clash-protection)
        string(MAKE_C_IDENTIFIER "BINGUSCHAT_HAS${flag}" flag_variable)
        check_cxx_compiler_flag(${flag} ${flag_variable})
        if(${flag_variable})
            target_compile_options(binguschat_options INTERFACE ${flag})
        endif()
    endforeach()

    # _FORTIFY_SOURCE only works with optimization.
    target_compile_definitions(binguschat_options INTERFACE
        $<$<NOT:$<CONFIG:Debug>>:_FORTIFY_SOURCE=3>)
endif()

set(binguschat_sanitizers "")

if(BINGUSCHAT_ASAN)
    list(APPEND binguschat_sanitizers address)
endif()

if(BINGUSCHAT_UBSAN)
    list(APPEND binguschat_sanitizers undefined)
endif()

if(BINGUSCHAT_TSAN)
    list(APPEND binguschat_sanitizers thread)
endif()

if(binguschat_sanitizers)
    list(JOIN binguschat_sanitizers "," binguschat_sanitizer_list)

    # Sanitized builds keep frame pointers for readable reports, and stop at the first UB finding.
    target_compile_options(binguschat_options INTERFACE
        -fsanitize=${binguschat_sanitizer_list}
        -fno-omit-frame-pointer
        $<$<BOOL:${BINGUSCHAT_UBSAN}>:-fno-sanitize-recover=undefined>)
    target_link_options(binguschat_options INTERFACE -fsanitize=${binguschat_sanitizer_list})

    message(STATUS "Binguschat sanitizers: ${binguschat_sanitizer_list}")
endif()
