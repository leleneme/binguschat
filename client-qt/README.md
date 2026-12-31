# Binguschat client

C++26 core and Qt 6 desktop application. `cmake --preset clang-debug && cmake --build --preset clang-debug`,
then `ctest --preset clang-debug --parallel`; presets are listed in `CMakePresets.json`.

## Prerequisites

- CMake 3.31, Ninja, Clang 21 or newer (no other compiler), Qt 6.8 or newer
  (`-DBINGUSCHAT_BUILD_UI=OFF` for the core alone).
- The voice engine in `voice/`, over LiveKit's prebuilt libwebrtc, covers Linux and Windows x86-64.
  `BINGUSCHAT_BUILD_VOICE` is on there and off elsewhere. It also needs Git and, on Linux, the libX11
  and PipeWire development files, and FFmpeg's (libavcodec) to encode the shared screen on the GPU,
  unless `BINGUSCHAT_HARDWARE_VIDEO` is off.
- The first configure with voice on needs network access: it downloads libwebrtc (`webrtc-a545de4`,
  156 MB for Linux, 114 MB for Windows) and RNNoise, both pinned by SHA-256.
- GIF search needs a Klipy API key, which is optional. Put it in the file `klipy-key` at the root of the
  repository (Git ignores it), or point `BINGUSCHAT_KLIPY_KEY_FILE` at another file. The key is compiled into
  the program. Without one, only the saved GIFs are offered.
- Windows builds use clang-cl with the MSVC runtime and SDK. They are cross-compiled from Linux in a Podman container (`tools/windows/build.sh`); porting and building
  notes are in `WINDOWS.md`.

## Log

The client logs to stdout and to `binguschat.log` next to the program: failures, the state of calls, and which
encoder a shared screen uses, with the reason when a GPU encoder does not open. The file starts over at the
next start once it passes 5 MB.

## Texts

Every text the client shows is in `ui/strings/en.json`, grouped by screen. The code holds only IDs:
`qsTrId("login.sign_in")` in QML, `qtTrId("login.sign_in")` in C++. `%1` stands for a value and `%n` for a
count; a text with a count has the forms `one` and `other`. An ID without a text shows as the ID itself and
is logged. `just client strings` finds missing and unused texts.
