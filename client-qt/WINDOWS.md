# Windows: porting and building

Notes for bringing the client to Windows x86-64: what is missing for parity with Linux, what to
install on the build machine, and how to make the build reproducible. Releases are a zip of the
program for now; an installer and an updater come later.

Nothing here has been built on Windows yet. Statements about Windows behavior that were not tried
are marked "verify".

## State of the code

Already in place:

- `BINGUSCHAT_BUILD_VOICE` defaults to ON on Windows x86-64 with an MSVC-style compiler. The
  configure refuses MinGW, because LiveKit's prebuilt libwebrtc
  (`webrtc-win-x64-release.zip`, pinned by SHA-256 in `voice/CMakeLists.txt`) is built for the MSVC
  ABI. Everything uses the release C runtime (`/MD`).
- `cmake/BinguschatOptions.cmake` knows clang-cl's MSVC-style options. Warnings become errors
  there too.
- libcurl uses Schannel and the Windows certificate store. That is also why the Linux symbol
  isolation step (`ld -r` and `objcopy`) is skipped on Windows, and the crate is linked as it is,
  with the system libraries webrtc-sys asks for.
- User folders (`core/src/paths.cpp`):
  - settings in `%APPDATA%\Binguschat`;
  - data in `%LOCALAPPDATA%\Binguschat`;
  - cache in `%LOCALAPPDATA%\Binguschat\Cache`.

  Nothing is written next to the program, so a new zip can replace the old one.
- Screen and window capture, and the camera, go through Qt Multimedia, which has Windows
  backends.
- The patched `webrtc-sys` (`voice/vendor/webrtc-sys/BINGUSCHAT.md`) is not Linux-specific:
  - RNNoise and the capture step;
  - the audio device proxy keeping the chosen devices (it handles both the index and the Windows
    default-device overloads);
  - `Terminate` doing nothing.

Missing before a first Windows build runs well:

- **No console window.** `binguschat` needs `WIN32_EXECUTABLE ON`; without it, every start opens a
  console next to the window.
- **Icon and version information.** The executable needs a resource file (`.rc`) with the icon and
  `VERSIONINFO`, so Explorer, the taskbar and Alt-Tab show the app's icon.
- **A configure preset** for clang-cl with lld-link (see "Making the build reproducible").

## Feature parity

### Application audio in screen sharing

This is the main gap. On Linux, `voice/src/app_audio.rs` lists the applications that are playing
and mixes the ones picked (or all but ours) through PipeWire. Elsewhere `app_audio_stub.rs` does
nothing, and `ui/src/screen_share_dialog.cpp` disables the sound option behind `#ifdef Q_OS_LINUX`.

Windows has the right tool: **WASAPI process loopback**.

- **Capturing.** `ActivateAudioInterfaceAsync` on `VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK`, with
  `AUDIOCLIENT_ACTIVATION_PARAMS` of type `AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK`, captures
  one process tree's sound. Two modes:
  - `PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE`: that process and its children;
  - `PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE`: everything except it.

  **Exclude with our own process ID** is exactly the "All" selection: every application but this
  one, including those that start playing later. That is one stream, with no mixing.
- **Picking applications** is one include stream per chosen process. The existing mixer (the lag
  and idle limits in `app_audio.rs`) can mix them, so it should move to a module both platforms
  share.
- **Format.** Ask for 48 kHz stereo float with `AUDCLNT_STREAMFLAGS_LOOPBACK` and
  `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM` (verify that process loopback converts). Event-driven
  capture in 10 ms frames matches `FRAME_SAMPLES`.
- **Listing who is playing.** For each render endpoint (`IMMDeviceEnumerator`), use
  `IAudioSessionManager2`, then `IAudioSessionEnumerator`, then `IAudioSessionControl2`. That gives
  each session's process ID, display name, icon path and state. New sessions arrive through
  `IAudioSessionNotification`; a session ending through `IAudioSessionEvents`.
  - Many sessions have an empty display name. Take the name from the executable's version
    information (`FileDescription`), or its file name.
  - Group the sessions by process tree, as the Linux code groups streams by application.
- **Icons.** On Linux, `App::icon` is an icon theme name. On Windows it would be the session's icon
  path, or the executable's path for Qt to extract the icon from (`QFileIconProvider`). The UI has
  to accept both.
- **Requirements.** Process loopback exists since Windows 10 version 2004 (build 19041) and
  needs Windows SDK 10.0.20348 or newer (`audioclientactivationparams.h`).
  - Windows 10 LTSC 2021 (build 19044) has it; LTSC 2019 (build 17763) does not.
  - Check the build number at runtime, and leave the option disabled with a tooltip where it is
    missing.
- **Where it goes.** An `app_audio_windows.rs` with the same interface (`start`, `watch`, `capture`,
  the `App` list and frame callbacks) behind `#[cfg(windows)]`, on the `windows` crate
  (`Win32_Media_Audio`, `Win32_System_Com`).
  - Every call to `ActivateAudioInterfaceAsync` and the capture loop needs a thread with COM
    initialized as multithreaded.
  - The `#ifdef Q_OS_LINUX` lines in `screen_share_dialog.cpp` become a check of whether the engine
    supports application audio.
- **Later, a Discord-like touch:** when a window is shared, preselect the audio of that window's
  process (`GetWindowThreadProcessId` on the captured window).

### Hardware video encoding

The pinned `webrtc-sys` has hardware encoders only on Linux (VA-API, NVIDIA). On Windows, encoding
is OpenH264 in software, so 1440p or 60 fps screen sharing may be heavy.

The plan in `addrs/06-voice-client.md` stands: an FFmpeg-backed encoder factory in a `webrtc-sys`
fork, with NVENC, AMF, QuickSync and Media Foundation on Windows.

### Desktop notifications

`ui/src/notifications.cpp` only has the D-Bus notifier. Everywhere else the `NoNotifier` is used,
so Windows shows no notifications.

- **Simple first step.** A `QSystemTrayIcon` notifier: `showMessage` becomes a toast on Windows 10.
  Clicks come back through `messageClicked`, but without saying which notification was clicked.
  Keep only the latest notification's key for activation.
- **Proper version.** WinRT toasts (`ToastNotificationManager`) with an AppUserModelID.
  - An unpackaged app without a Start Menu shortcut can register its ID under
    `HKCU\Software\Classes\AppUserModelId\<id>` (`DisplayName`, `IconUri`) and call
    `SetCurrentProcessExplicitAppUserModelID` (verify on LTSC 2021).
  - That gives grouping, avatars in the toast, and activation that says which channel to open.
  - It fits better once an installer creates the shortcut.

### Things to check in the first runs

- **Audio devices.**
  - The Windows device module lists its own "default" and "default communication" entries. Check
    how they show in the device list, and that a chosen device survives joining a call (the proxy
    patch covers the `WindowsDeviceType` overload too).
  - Device IDs are GUIDs on Windows, but the store matches devices by name, as on Linux.
- **Microphone privacy.** "Let desktop apps access your microphone" (Settings → Privacy) turned
  off gives silence or a failed start. The microphone check should show that as an error, not a
  silent meter.
- **Echo cancellation and RNNoise** under clang-cl:
  - `voice/vendor/webrtc-sys/build.rs` compiles RNNoise with `cc`, and `-Wno-cpp` is only added
    if supported. Check that it builds without warnings breaking the build.
  - Check that the 48 kHz processing rate holds with the Windows capture path.
- **Screen capture.** Qt uses Windows Graphics Capture or DXGI duplication. Check:
  - the frame format (BGRA is expected);
  - that the mouse cursor shows;
  - the yellow capture border Windows 10 draws around captured windows (it can only be turned off
    on Windows 11);
  - performance at 1440p60.
- **The camera.** Qt's FFmpeg backend uses Media Foundation for cameras. "N" editions of Windows
  lack Media Foundation until the Media Feature Pack is installed.
- **High DPI and fonts.**
  - Fractional scaling (125%, 150%) with the custom style, and the embedded Adwaita fonts under
    DirectWrite.
  - The dark title bar when the app is dark.
- **Secrets.** No platform keychain is used yet on any platform. When it comes, Windows uses the
  Credential Manager (`addrs/04-client.md`, table of libraries).

## What to install on the build machine

These steps are for setting up a Windows machine (or VM) by hand. The tools below don't need the
Microsoft Store or winget, so they work on Windows 10 Enterprise LTSC.

Use **LTSC 2021**, which is build 19044: LTSC 2019 lacks process loopback (see above). Don't use
an "N" edition; if you have one, install the Media Feature Pack.

Machine settings:

- 100 GB of disk or more, 16 GB of RAM.
- **Developer Mode** (Settings → Update & Security → For developers). Configuring links
  `compile_commands.json` with a symlink, which needs it.
- **Long paths**, in an administrator prompt:
  ```
  reg add HKLM\SYSTEM\CurrentControlSet\Control\FileSystem /v LongPathsEnabled /t REG_DWORD /d 1 /f
  ```
- A Windows Defender exclusion for the source and build folders; builds are much slower without
  one.
- In a VM, pass a USB headset or webcam through to test voice and video.

Tools, each from its own installer:

| Tool | Where | Notes |
| --- | --- | --- |
| Visual Studio Build Tools (2022 or newer) | visualstudio.microsoft.com, "Tools for Visual Studio" | "Desktop development with C++" with MSVC, a Windows SDK of 10.0.20348 or newer, and "C++ Clang tools for Windows". To pin a version, make an offline layout (`vs_buildtools.exe --layout C:\vslayout --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --lang en-US`) and install from it. |
| LLVM 21 or newer | github.com/llvm/llvm-project/releases, `LLVM-<version>-win64.exe` | clang-cl and lld-link. The clang that comes with Visual Studio is likely too old for C++26 (verify). Uses Visual Studio's standard library and the SDK. |
| CMake 3.31 or newer | cmake.org, the `.msi` | Add it to `PATH` for all users. |
| Ninja | github.com/ninja-build/ninja/releases, `ninja-win.zip` | A single `ninja.exe` on `PATH`. |
| Git for Windows | git-scm.com | Run `git config --global core.autocrlf false` and `git config --global core.longpaths true` before cloning. |
| Rust | rustup.rs, `rustup-init.exe` | Host `x86_64-pc-windows-msvc`, the stable channel. |
| Qt 6.12.1, MSVC 64-bit | The Qt online installer (needs a Qt account), or `aqtinstall` (below) | Modules: Qt Multimedia, Qt Shader Tools; Qt SVG if offered separately. Debug symbols are optional. |
| Python 3 | python.org | Only for `aqtinstall` and `tools/generate_emoji.py`; the build itself does not run Python. |

`aqtinstall` fetches Qt from Qt's mirrors without an account, at an exact version, so it suits a
reproducible setup:

```
py -m pip install aqtinstall
py -m aqt install-qt windows desktop 6.12.1 win64_msvc2022_64 -m qtmultimedia qtshadertools -O C:\Qt
```

Check the architecture and module names with `py -m aqt list-qt windows desktop --arch 6.12.1` and
`--modules 6.12.1 win64_msvc2022_64`.

Build from the "x64 Native Tools Command Prompt", so the linker and the SDK are found. Point CMake
at Qt with `-DCMAKE_PREFIX_PATH=C:\Qt\6.12.1\msvc2022_64`.

## Making the build reproducible

Two separate goals:

1. **The same inputs every time**: exact versions of every tool and dependency, no download that
   isn't pinned.
2. **The same output every time**: building one commit twice gives byte-identical files, so
   anyone can check a release against the source.

### Inputs

- **Dependencies are already pinned.** Every `FetchContent_Declare` has a `URL_HASH`: curl, glaze,
  SQLite, Adwaita fonts, Twemoji, Corrosion and libwebrtc. The crates come from `voice/Cargo.lock`
  with `--locked`. libwebrtc reaches webrtc-sys through `LK_CUSTOM_WEBRTC`, so the crate downloads
  nothing of its own.
- **Prove nothing else is downloaded.** Fill the caches once, then build with the network off:
  - set `FETCHCONTENT_BASE_DIR` to a cache folder and run a normal configure;
  - run `cargo fetch --locked` with a fixed `CARGO_HOME`;
  - build with `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` and `CARGO_NET_OFFLINE=true`.
- **Pin the tools.**
  - a `voice/rust-toolchain.toml` with an exact Rust version and the `x86_64-pc-windows-msvc`
    target;
  - exact LLVM, CMake and Ninja versions;
  - Qt through `aqtinstall` at 6.12.1;
  - Visual Studio from a saved offline layout, or the MSVC runtime and SDK from `xwin` (below) at
    a pinned manifest version.

### Outputs

- **Deterministic objects and links:**
  - clang-cl `/Brepro`, and lld-link `/Brepro` (no timestamps; the PE timestamp becomes a hash);
  - source paths mapped to a fixed prefix: `/clang:-ffile-prefix-map=<source>=.`;
  - lld-link `/pdbaltpath:%_PDB%`, so the executable doesn't record the build folder's PDB path;
  - for Rust: `--remap-path-prefix` for the source and `CARGO_HOME`, `-C link-arg=/Brepro`, and
    `CARGO_INCREMENTAL=0`.
- **Fixed build path.** Build in a fixed folder (for example `C:\b\binguschat`, or a fixed path in
  a container). Mapping covers most paths, but not all third-party build scripts.
- **No timestamps in code.** Nothing may use `__DATE__` or `__TIME__` (none does today);
  clang's `-Wdate-time` makes that an error. Anything that needs a date takes `SOURCE_DATE_EPOCH`,
  set from the commit time.
- **The release zip:**
  - `binguschat.exe`;
  - the Qt DLLs and plugins it uses (`windeployqt --release --no-translations
    --no-compiler-runtime`, or a fixed list kept in the repository);
  - the MSVC runtime DLLs copied next to it (`vcruntime140.dll`, `vcruntime140_1.dll`,
    `msvcp140.dll`, from the pinned Build Tools' `redist` folder; Microsoft allows this
    app-local copy);
  - files in sorted order with a fixed modification time (`SOURCE_DATE_EPOCH`).
- **PDBs** go in a separate symbols archive, kept for crash reports, not shipped.
- **Checking.** Build twice, in two folders and ideally on two machines, and compare SHA-256 sums.
  `diffoscope` shows where two builds differ.

### Where to build: cross-compiling from Linux (recommended)

The whole Windows build can run on Linux, in a container:

- clang-cl and lld-link (LLVM 21);
- the MSVC runtime and the Windows SDK, fetched with `xwin` at a pinned version;
- Rust's `x86_64-pc-windows-msvc` target, with `cargo-xwin`'s environment;
- Qt 6.12.1 for MSVC from `aqtinstall`;
- a Linux Qt 6.12.1 for the host tools (`moc`, `rcc`, `uic`, `qsb`), given with `QT_HOST_PATH`.

Why this route:

- A container image digest pins every tool at once, which is the easiest way to make builds
  reproducible.
- There's no slow VM to work in: the VM, or the mounted disk, is only needed to run and test the
  zip.

Known risks:

- **Licensing.** `xwin` downloads Microsoft's runtime and SDK under Microsoft's license. That's
  fine for our own builds, but don't publish an image that contains them.
- **Rust build scripts.** `webrtc-sys/build.rs` and the `cc` crate have to detect the cross
  clang-cl. `cargo-xwin` sets the variables for this, but our vendored build script adds
  RNNoise and the capture step, so check those too.
- **Case of include names.** Linux file names are case-sensitive. Our code writes `windows.h` and
  `shlobj.h` in lowercase, and `xwin` adds links for the usual case variants, but third-party
  headers may not match.
- **No `windeployqt` on Linux.** Keep the list of Qt DLLs and plugins in the repository. Make it
  once from a native build, or by reading the executable's imports (`llvm-readobj --coff-imports`)
  and Qt's plugin folders.
- **Resources.** The `.rc` file is compiled with `llvm-rc` (CMake picks it as the RC compiler with
  clang-cl).

A native build in the Windows VM with the tools above is the fallback, and a good first reference:
its zip shows which DLLs and plugins are needed, and comparing it with the cross build catches
anything the cross build gets wrong.

## Order of work

1. A clang-cl preset, `WIN32_EXECUTABLE`, the `.rc` file, and a first build (cross or native) that
   starts and logs in.
2. The release zip with the Qt files and the runtime, then making it reproducible: same hash from
   two builds.
3. Testing in the VM: voice, devices, camera, screen sharing, high DPI.
4. Application audio through process loopback.
5. Notifications.
6. Later: hardware encoding, then an installer and updater (Velopack; its default install folder
   `%LOCALAPPDATA%\<pack id>` must not be `Binguschat`, which holds the user's data).
