# Copyright (c) 2026 leleneme
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

# Run with cmake -P. Turns the crate's static library into one whose only global symbols are the C
# API's: libwebrtc brings its own BoringSSL (and more) under the names libssl and libcrypto use, and
# in one executable those definitions would replace OpenSSL's for libcurl and everything else.
#
# Inputs: ARCHIVE, HEADER (the C API's), OUTPUT, and the binutils LINKER, NM, OBJCOPY, AR and AWK.
# Weak symbols stay global: they are inline functions and templates, which the linker merges, and
# making a merged definition local leaves the copies it dropped referenced.

file(READ "${HEADER}" header)
string(REGEX MATCHALL "bv_[a-z_]+\\(" calls "${header}")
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

set(undefine_flags "")

foreach(call IN LISTS calls)
    list(APPEND undefine_flags -u "${call}")
endforeach()

# Only what the C API reaches is taken from the archive, as in a normal link.
execute_process(
    COMMAND "${LINKER}" -r ${undefine_flags} "${ARCHIVE}" -o "${combined}"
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

file(REMOVE "${OUTPUT}" "${combined}" "${defined}" "${localized}")

execute_process(
    COMMAND "${AR}" qc "${OUTPUT}" "${isolated}"
    RESULT_VARIABLE status
    ERROR_VARIABLE message)

file(REMOVE "${isolated}")

if(NOT status EQUAL 0)
    message(FATAL_ERROR "Archiving the isolated engine failed:\n${message}")
endif()
