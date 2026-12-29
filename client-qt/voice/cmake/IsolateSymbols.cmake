# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

# Run with cmake -P. Links OBJECTS with what they need from LIBRARIES into one relocatable object,
# keeps only the bv_ functions of HEADER global, and archives it as OUTPUT.

file(READ "${HEADER}" header)
string(REGEX MATCHALL "bv_[a-z0-9_]+\\(" calls "${header}")
list(TRANSFORM calls REPLACE "\\($" "")
list(REMOVE_DUPLICATES calls)

if(NOT calls)
    message(FATAL_ERROR "No bv_ functions found in ${HEADER}")
endif()

set(combined "${OUTPUT}.o")
set(exported "${OUTPUT}.symbols")

list(JOIN calls "\n" exported_text)
file(WRITE "${exported}" "${exported_text}\n")
list(TRANSFORM calls PREPEND "--undefined=")

# Without their COMDAT groups, weak definitions can be made local like the rest.
execute_process(
    COMMAND "${LINKER}" -r --force-group-allocation ${calls} "${OBJECTS}" ${LIBRARIES} -o "${combined}"
    COMMAND_ERROR_IS_FATAL ANY)

execute_process(
    COMMAND "${OBJCOPY}" "--keep-global-symbols=${exported}" "${combined}"
    COMMAND_ERROR_IS_FATAL ANY)

file(REMOVE "${OUTPUT}")

execute_process(
    COMMAND "${AR}" qcs "${OUTPUT}" "${combined}"
    COMMAND_ERROR_IS_FATAL ANY)

file(REMOVE "${combined}" "${exported}")
