# Binguschat client

C++26 core and Qt 6 desktop application. `cmake --preset clang-debug && cmake --build --preset clang-debug`,
then `ctest --preset clang-debug --parallel`; presets are listed in `CMakePresets.json`.

## Prerequisites

- CMake 3.31, Ninja, Clang 21 or newer (no other compiler), Qt 6.8 or newer
  (`-DBINGUSCHAT_BUILD_UI=OFF` for the core alone).
- The voice engine is being rewritten in C++, as a static library in `voice/` over LiveKit's prebuilt
  libwebrtc. For now it covers Linux x86-64 only, with audio only. `BINGUSCHAT_BUILD_VOICE` is on
  there and off elsewhere.
- The first configure with voice on needs network access: it downloads libwebrtc (`webrtc-a545de4`,
  156 MB), pinned by SHA-256.
- The sources in `voice/vendor` are for reference only and are not built.
- Windows builds use clang-cl with the MSVC runtime and SDK, and have no voice for now. They are
  cross-compiled from Linux in a Podman container (`tools/windows/build.sh`); porting and building
  notes are in `WINDOWS.md`.
