# Copyright (c) 2026 leleneme
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

# Configure-time checks for the voice engine's build prerequisites.

include_guard(GLOBAL)

# libwebrtc's C++ glue is built by the crate's build script with clang; GCC would miscompile
# libc++'s types silently, so a missing or old clang stops the configure here.
function(binguschat_voice_require_clang minimum_major)
    find_program(BINGUSCHAT_VOICE_CLANGXX NAMES clang++)

    if(NOT BINGUSCHAT_VOICE_CLANGXX)
        message(FATAL_ERROR
            "The voice engine needs clang ${minimum_major} or newer (clang++ on PATH) to build "
            "libwebrtc's C++ glue. Install clang, or configure with -DBINGUSCHAT_BUILD_VOICE=OFF.")
    endif()

    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/clang_version.cpp" "__clang_major__\n")

    execute_process(
        COMMAND "${BINGUSCHAT_VOICE_CLANGXX}" -E -P -x c++ "${CMAKE_CURRENT_BINARY_DIR}/clang_version.cpp"
        OUTPUT_VARIABLE major
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE status)

    if(NOT status EQUAL 0 OR NOT major MATCHES "^[0-9]+$")
        message(FATAL_ERROR "Could not read the version of ${BINGUSCHAT_VOICE_CLANGXX}")
    endif()

    if(major LESS minimum_major)
        message(FATAL_ERROR
            "The voice engine needs clang ${minimum_major} or newer, but ${BINGUSCHAT_VOICE_CLANGXX} "
            "is clang ${major}.")
    endif()

    message(STATUS "Voice engine: clang ${major} (${BINGUSCHAT_VOICE_CLANGXX})")
endfunction()

# The libwebrtc release the crate's build script expects is a constant in the webrtc-sys-build
# crate that Cargo.lock selects. Fails when it is not the release pinned in CMake.
function(binguschat_voice_check_webrtc_pin manifest pinned_tag)
    get_target_property(cargo Rust::Cargo IMPORTED_LOCATION)

    execute_process(
        COMMAND "${cargo}" metadata --locked --format-version 1 --manifest-path "${manifest}"
        OUTPUT_VARIABLE metadata
        ERROR_VARIABLE metadata_error
        RESULT_VARIABLE status)

    if(NOT status EQUAL 0)
        message(FATAL_ERROR "cargo metadata failed:\n${metadata_error}")
    endif()

    string(JSON package_count LENGTH "${metadata}" packages)
    math(EXPR last "${package_count} - 1")
    set(crate_manifest "")

    foreach(index RANGE ${last})
        string(JSON name GET "${metadata}" packages ${index} name)

        if(name STREQUAL "webrtc-sys-build")
            string(JSON crate_manifest GET "${metadata}" packages ${index} manifest_path)
            break()
        endif()
    endforeach()

    if(NOT crate_manifest)
        message(FATAL_ERROR "webrtc-sys-build is not in ${manifest}'s dependency graph")
    endif()

    get_filename_component(crate_directory "${crate_manifest}" DIRECTORY)
    file(READ "${crate_directory}/src/lib.rs" crate_source)

    if(NOT crate_source MATCHES "WEBRTC_TAG: &str = \"([^\"]+)\"")
        message(FATAL_ERROR "No WEBRTC_TAG found in ${crate_directory}/src/lib.rs; update this check")
    endif()

    if(NOT CMAKE_MATCH_1 STREQUAL pinned_tag)
        message(FATAL_ERROR
            "libwebrtc mismatch: the locked webrtc-sys-build expects ${CMAKE_MATCH_1}, but "
            "voice/CMakeLists.txt pins ${pinned_tag}. Update BINGUSCHAT_WEBRTC_TAG and the archive "
            "hash together (the hash is in the release's GitHub API digest).")
    endif()

    message(STATUS "Voice engine: libwebrtc ${pinned_tag} matches the locked crates")
endfunction()
