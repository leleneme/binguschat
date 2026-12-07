#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme
#
# Cross-compiles the client for Windows in a Podman container; see WINDOWS.md.
#
#   tools/windows/build.sh           build into build/windows-cross-release
#   tools/windows/build.sh package   build, then zip the program and, apart, its PDBs
#   tools/windows/build.sh image     build only the image
#   tools/windows/build.sh shell     a shell in the container, for debugging
#   tools/windows/build.sh clean     delete the build folder

set -euo pipefail

client="$(cd "$(dirname "$0")/../.." && pwd)"
inputs="$client/tools/windows"
preset=windows-cross-release
build="$client/build/$preset"

# The tag follows what the image is made from, so a change builds a new one.
tag="$(cat "$inputs/Containerfile" "$inputs/fetch_qt.py" "$inputs/qt.lock" | sha256sum | cut -c1-12)"
image="localhost/binguschat-windows-cross:$tag"

# A new image replaces the older ones, which take several GB each.
build_image() {
    if podman image exists "$image"; then
        return
    fi

    podman build -t "$image" -f "$inputs/Containerfile" "$inputs"

    podman images --format '{{.Repository}}:{{.Tag}}' localhost/binguschat-windows-cross \
        | grep -vx "$image" | xargs -r podman rmi
    podman image prune -f > /dev/null
}

# The source is always at /src/client-qt in the container, so paths in the output do not depend on
# where the checkout is. Cargo's downloads stay in the build folder. Times that end up in the output
# (Qt's resources, the zip) are the last commit's. Rust links through rust-link.sh.
run() {
    build_image
    mkdir -p "$build"

    local epoch
    epoch="$(git -C "$client" log -1 --format=%ct)"

    podman run --rm --userns=keep-id --security-opt label=disable \
        -v "$client:/src/client-qt" \
        -e CARGO_HOME="/src/client-qt/build/$preset/cargo-home" \
        -e SOURCE_DATE_EPOCH="$epoch" \
        -e QT_RCC_SOURCE_DATE_OVERRIDE="$epoch" \
        -e CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER=/src/client-qt/tools/windows/rust-link.sh \
        -w /src/client-qt \
        "$image" "$@"
}

version="$(sed -n 's/^    VERSION \([0-9.]*\)$/\1/p' "$client/CMakeLists.txt" | head -n 1)"
name="binguschat-$version-windows-x64"

# In the container, from /src/client-qt.
package_script="
    set -e
    cmake --preset $preset
    cmake --build --preset $preset

    out=build/$preset
    rm -rf \$out/$name \$out/symbols \$out/$name.zip \$out/$name-symbols.zip
    cmake --install \$out --prefix \$out/$name
    python -I tools/windows/make_zip.py \$out/$name \$out/$name.zip

    mkdir \$out/symbols
    cp \$out/ui/binguschat.pdb \$out/voice/binguschat_voice.pdb \$out/symbols/
    python -I tools/windows/make_zip.py \$out/symbols \$out/$name-symbols.zip
    rm -rf \$out/$name \$out/symbols
"

case "${1:-build}" in
build)
    run bash -c "cmake --preset $preset && cmake --build --preset $preset"
    ;;
package)
    run bash -c "$package_script"
    sha256sum "$build/$name.zip" "$build/$name-symbols.zip"
    ;;
image)
    build_image
    ;;
shell)
    run bash
    ;;
clean)
    rm -rf "$build"
    ;;
*)
    echo "usage: $0 [build|package|image|shell|clean]" >&2
    exit 2
    ;;
esac
