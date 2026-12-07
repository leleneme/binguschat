# Binguschat client

C++26 core and Qt 6 desktop application. `cmake --preset gcc-debug && cmake --build --preset gcc-debug`,
then `ctest --preset gcc-debug --parallel`; presets are listed in `CMakePresets.json`.

## Prerequisites

- CMake 3.31, Ninja, GCC or Clang with C++26, Qt 6.8 or newer (`-DBINGUSCHAT_BUILD_UI=OFF` for the core alone).
- For the voice engine (`BINGUSCHAT_BUILD_VOICE`, on by default on Linux and Windows x86-64):
  - Rust and Cargo (stable, edition 2024). Crates are fetched with `--locked` from `voice/Cargo.lock`.
  - Linux: `clang++` 21 or newer on `PATH`: libwebrtc's C++ glue must be built with it, and the configure
    fails without it. Do not set `CC` or `CXX` for the build.
  - Linux: development packages for glib-2.0, gobject-2.0, gio-2.0 and xtst (found with pkg-config).
  - Windows: clang-cl with the MSVC build tools (MinGW cannot link the MSVC-built libwebrtc). Windows builds are
    cross-compiled from Linux in a Podman container (`tools/windows/build.sh`); porting and building notes are in
    `WINDOWS.md`.
  - Network access on the first configure for Corrosion, libwebrtc (156 MB on Linux, 690 MB extracted) and
    crates.
  - Disk: a debug build of the voice engine takes about 4 GB, and about a minute on 24 threads
    (8 CPU-minutes, 1.3 GB of memory at peak).
- Other platforms have no libwebrtc archive wired in yet: configure with `-DBINGUSCHAT_BUILD_VOICE=OFF`.
