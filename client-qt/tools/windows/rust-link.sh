#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme
#
# lld-link for Rust. rustc hands the linker files in a temporary folder with a random name
# (deps/rustcXXXXXX), and lld-link writes their paths into the PDB, so no two PDBs would match.
# Here the linker gets them through a link with a fixed name instead.

set -euo pipefail

pattern='(/[^ :]*/)(rustc[A-Za-z0-9]{6})/'
temporary=""

for arg in "$@"; do
    if [[ $arg =~ $pattern ]]; then
        temporary="${BASH_REMATCH[1]}${BASH_REMATCH[2]}"
        break
    fi
done

if [[ -z $temporary ]]; then
    exec lld-link "$@"
fi

fixed="$(dirname "$temporary")/rustc-link"
ln -sfn "$(basename "$temporary")" "$fixed"

args=("${@//"$temporary"/"$fixed"}")
status=0
lld-link "${args[@]}" || status=$?

rm -f "$fixed"
exit "$status"
