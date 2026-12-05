# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

# Run with cmake -P. Turns the crate's static library into one whose only global symbols are the C
# API's: libwebrtc brings its own BoringSSL (and more) under the names libssl and libcrypto use, and
# in one executable those definitions would replace OpenSSL's for libcurl and everything else.
#
# Inputs: ARCHIVE, HEADER (the C API's), OUTPUT, and the binutils LINKER, NM, OBJCOPY, AR and AWK.
# Weak symbols stay global: they are inline functions and templates, which the linker merges, and
# making a merged definition local leaves the copies it dropped referenced.

file(READ "${HEADER}" header)
string(REGEX MATCHALL "bv_[a-z0-9_]+\\(" calls "${header}")
list(TRANSFORM calls REPLACE "\\($" "")
list(REMOVE_DUPLICATES calls)

if(NOT calls)
    message(FATAL_ERROR "No bv_ functions found in ${HEADER}")
endif()

get_filename_component(work "${OUTPUT}" DIRECTORY)
set(combined "${work}/voice_combined.o")
set(isolated "${work}/voice_isolated.o")
set(exported "${work}/voice_exported.txt")
set(defined "${work}/voice_defined.txt")
set(localized "${work}/voice_localized.txt")

list(JOIN calls "\n" exported_text)
file(WRITE "${exported}" "${exported_text}\n")

# libwebrtc carries weak stand-ins for PipeWire's functions, which call through pointers it fills only
# once it loads PipeWire for its own screen capture. The engine links PipeWire itself: hiding them
# sends every call, the engine's and libwebrtc's, to PipeWire.
set(input "${work}/voice_input.a")
set(stubs_member "pipewire_stubs.o")
set(stubs "${work}/${stubs_member}")
set(stub_symbols "${work}/voice_stub_symbols.txt")

file(COPY_FILE "${ARCHIVE}" "${input}")

execute_process(
    COMMAND "${AR}" t "${input}"
    OUTPUT_VARIABLE members
    RESULT_VARIABLE status)

if(NOT status EQUAL 0)
    message(FATAL_ERROR "Listing the members of ${ARCHIVE} failed")
endif()

string(REPLACE "\n" ";" members "${members}")

if(stubs_member IN_LIST members)
    execute_process(
        COMMAND "${AR}" x "${input}" "${stubs_member}"
        WORKING_DIRECTORY "${work}"
        RESULT_VARIABLE status)

    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Extracting ${stubs_member} failed")
    endif()

    execute_process(
        COMMAND "${NM}" --defined-only "${stubs}"
        COMMAND "${AWK}" "NF == 3 && $2 == \"W\" && $3 ~ /^pw_/ { print $3 }"
        OUTPUT_FILE "${stub_symbols}"
        RESULT_VARIABLE status)

    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Listing the PipeWire stand-ins failed")
    endif()

    execute_process(
        COMMAND "${OBJCOPY}" "--localize-symbols=${stub_symbols}" "${stubs}"
        RESULT_VARIABLE status
        ERROR_VARIABLE message)

    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Hiding the PipeWire stand-ins failed:\n${message}")
    endif()

    execute_process(
        COMMAND "${AR}" r "${input}" "${stubs}"
        RESULT_VARIABLE status)

    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Replacing ${stubs_member} failed")
    endif()

    file(REMOVE "${stubs}" "${stub_symbols}")
endif()

set(undefine_flags "")

foreach(call IN LISTS calls)
    list(APPEND undefine_flags -u "${call}")
endforeach()

# Only what the C API reaches is taken from the archive, as in a normal link.
execute_process(
    COMMAND "${LINKER}" -r ${undefine_flags} "${input}" -o "${combined}"
    RESULT_VARIABLE status
    ERROR_VARIABLE message)

if(NOT status EQUAL 0)
    message(FATAL_ERROR "Combining ${ARCHIVE} failed:\n${message}")
endif()

execute_process(
    COMMAND "${NM}" -g --defined-only "${combined}"
    OUTPUT_FILE "${defined}"
    RESULT_VARIABLE status)

if(NOT status EQUAL 0)
    message(FATAL_ERROR "Listing the symbols of ${combined} failed")
endif()

# Strong definitions only (code, data, read-only data, bss, small data, common), minus the C API.
execute_process(
    COMMAND "${AWK}" "NR == FNR { keep[$1] = 1; next } NF == 3 && $2 ~ /^[TDBRSCG]$/ && !($3 in keep) { print $3 }"
        "${exported}" "${defined}"
    OUTPUT_FILE "${localized}"
    RESULT_VARIABLE status)

if(NOT status EQUAL 0)
    message(FATAL_ERROR "Selecting the symbols to hide failed")
endif()

execute_process(
    COMMAND "${OBJCOPY}" "--localize-symbols=${localized}" "${combined}" "${isolated}"
    RESULT_VARIABLE status
    ERROR_VARIABLE message)

if(NOT status EQUAL 0)
    message(FATAL_ERROR "Hiding symbols failed:\n${message}")
endif()

file(REMOVE "${OUTPUT}" "${input}" "${combined}" "${defined}" "${localized}")

execute_process(
    COMMAND "${AR}" qc "${OUTPUT}" "${isolated}"
    RESULT_VARIABLE status
    ERROR_VARIABLE message)

file(REMOVE "${isolated}")

if(NOT status EQUAL 0)
    message(FATAL_ERROR "Archiving the isolated engine failed:\n${message}")
endif()
