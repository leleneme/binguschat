# Windows: porting and building

Notes for bringing the client to Windows x86-64: what is missing for parity with Linux, what to
install on the build machine, and how to make the build reproducible. Releases are a zip of the
program for now; an installer and an updater come later.

The client cross-compiles from Linux into a release zip (see "Cross-compiling from Linux"), but it
has not run on Windows yet. Statements about Windows behavior that were not tried are marked
"verify".

## State of the code

Already in place:

- `BINGUSCHAT_BUILD_VOICE` defaults to ON on Windows x86-64 with an MSVC-style compiler. The
  configure refuses MinGW, because LiveKit's prebuilt libwebrtc
  (`webrtc-win-x64-release.zip`, pinned by SHA-256 in `voice/CMakeLists.txt`) is built for the MSVC
  ABI. Everything uses the release C runtime as a DLL (`/MD`), except the voice engine (below).
- `cmake/BinguschatOptions.cmake` knows clang-cl's MSVC-style options. Warnings become errors
  there too.
- libcurl uses Schannel and the Windows certificate store.
- **The voice engine is a DLL**, `binguschat_voice.dll`. LiveKit's libwebrtc is built with the
  static C runtime (`/MT`) and Qt with the DLL one (`/MD`); the linker refuses to mix them in one
  binary. So the crate is a `cdylib` that links the static runtime (`+crt-static`), and only the
  `bv_*` C API crosses into the executable. The DLL imports only Windows' own DLLs. The Linux
  symbol isolation step (`ld -r` and `objcopy`) is not needed: the DLL keeps libwebrtc's names to
  itself.
- `binguschat.exe` is a GUI program (no console window), with version information from
  `ui/src/binguschat.rc.in`.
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

Missing:

- **An icon.** The repository has none yet. Once it does, add an `ICON` line to
  `ui/src/binguschat.rc.in` (a `.ico` with 16 to 256 px sizes), so Explorer, the taskbar and Alt-Tab
  show it.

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

## Cross-compiling from Linux

Windows builds are made on Linux, in a Podman container:

```bash
tools/windows/build.sh            # build into build/windows-cross-release
tools/windows/build.sh package    # also the release zip and, apart, the PDBs
tools/windows/build.sh clean      # delete the build folder
```

`package` leaves `binguschat-<version>-windows-x64.zip` and `binguschat-<version>-windows-x64-symbols.zip`
in `build/windows-cross-release` and prints their SHA-256. The build folder takes about 4 GB.

### The image

`tools/windows/Containerfile`, built on first use as
`localhost/binguschat-windows-cross:<tag>`. The tag is a hash of the Containerfile, `fetch_qt.py`
and `qt.lock`, so changing any of them builds a new image, which then replaces the old one. The
image takes about 6 GB.

Everything in it is pinned:

- **Arch Linux** by image digest, with pacman reading the Arch archive of one day. That gives
  clang-cl, lld-link and the LLVM tools (`llvm-rc`, `llvm-lib`, `llvm-objdump`), CMake and Ninja.
- **Rust** at an exact version, with the `x86_64-pc-windows-msvc` target.
- **The MSVC runtime and the Windows SDK** from `xwin` (a checked release binary) at fixed
  manifest, CRT and SDK versions, in `/opt/xwin`.
- **Microsoft's C++ runtime DLLs** (`Microsoft.VC143.CRT`, the same version as xwin's CRT) from
  Visual Studio's package, checked by SHA-256, in `/opt/vcredist`.
- **Qt 6.12.1**: the MSVC build (Qt Base, SVG, Declarative, Multimedia, Shader Tools) and a Linux
  build for the host tools (`moc`, `rcc`, `uic`, `qsb`, `qmlcachegen`, `qmltyperegistrar`,
  `qmlimportscanner`), fetched by `tools/windows/fetch_qt.py` from Qt's
  repository and checked against `tools/windows/qt.lock`. Debug files are deleted. (`aqtinstall`
  can't read the new layout of Qt's repository.) After changing the Qt version, run
  `fetch_qt.py lock qt.lock` to write the lock again.

Microsoft's runtime and SDK are under Microsoft's license: fine for our own builds, but don't
publish the image.

### How the build works

- `cmake/windows-cross.cmake` is the toolchain file, used by the `windows-cross-release` preset
  (RelWithDebInfo, no tests).
- The voice crate is built by Corrosion for `x86_64-pc-windows-msvc`. The `cc` crate uses
  clang-cl through the `CC_x86_64_pc_windows_msvc` variables, and Rust links with lld-link. The
  linker finds the system libraries through `LIB`, set in the image, since Corrosion replaces
  `RUSTFLAGS`.
- `cmake --install` lays out the program folder (`cmake/WindowsBundle.cmake`): the executable, the
  Qt plugins the client loads (a fixed list), Qt's QML modules in `qml/` (those
  `qmlimportscanner` finds in the QML under `ui/`), a `qt.conf` pointing Qt at them, Microsoft's
  runtime DLLs, and every DLL the executable, plugins and QML modules import from Qt's folder or
  the voice engine's, found by reading the imports with `llvm-objdump`. That brings Qt's own DLLs,
  FFmpeg's and `binguschat_voice.dll`.

To add a Qt plugin, add it to the list in `cmake/WindowsBundle.cmake`; the DLLs it needs follow on
their own.

## The Windows machine

A Windows machine or VM is needed to run and test the zip, and for a native build if the cross
build ever gets something wrong. Nothing below needs the Microsoft Store or winget, so it works on
Windows 10 Enterprise LTSC.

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

### Building natively (fallback)

Tools, each from its own installer:

| Tool | Where | Notes |
| --- | --- | --- |
| Visual Studio Build Tools (2022 or newer) | visualstudio.microsoft.com, "Tools for Visual Studio" | "Desktop development with C++" with MSVC, a Windows SDK of 10.0.20348 or newer, and "C++ Clang tools for Windows". To pin a version, make an offline layout (`vs_buildtools.exe --layout C:\vslayout --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --lang en-US`) and install from it. |
| LLVM 21 or newer | github.com/llvm/llvm-project/releases, `LLVM-<version>-win64.exe` | clang-cl and lld-link. The clang that comes with Visual Studio is likely too old for C++26 (verify). Uses Visual Studio's standard library and the SDK. |
| CMake 3.31 or newer | cmake.org, the `.msi` | Add it to `PATH` for all users. |
| Ninja | github.com/ninja-build/ninja/releases, `ninja-win.zip` | A single `ninja.exe` on `PATH`. |
| Git for Windows | git-scm.com | Run `git config --global core.autocrlf false` and `git config --global core.longpaths true` before cloning. |
| Rust | rustup.rs, `rustup-init.exe` | Host `x86_64-pc-windows-msvc`, the stable channel. |
| Qt 6.12.1, MSVC 64-bit | The Qt online installer (needs a Qt account) | Modules: Qt Multimedia, Qt Shader Tools; Qt SVG if offered separately. Debug symbols are optional. |
| Python 3 | python.org | Only for `tools/generate_emoji.py`; the build itself does not run Python. |

Build from the "x64 Native Tools Command Prompt", so the linker and the SDK are found. Point CMake
at Qt with `-DCMAKE_PREFIX_PATH=C:\Qt\6.12.1\msvc2022_64`. `cmake --install` copies the runtime
DLLs from `VCToolsRedistDir`, which that prompt sets.

## Making the build reproducible

Two goals:

1. **The same inputs every time**: exact versions of every tool and dependency, no download that
   isn't pinned.
2. **The same output every time**: building one commit twice gives byte-identical zips, so anyone
   can check a release against the source.

### Inputs

- **Tools** are pinned by the image (see "The image").
- **Dependencies.** Every `FetchContent_Declare` has a `URL_HASH`: curl, glaze, SQLite, Adwaita
  fonts, Twemoji, Corrosion and libwebrtc. The crates come from `voice/Cargo.lock` with `--locked`.
  libwebrtc reaches webrtc-sys through `LK_CUSTOM_WEBRTC`, so the crate downloads nothing of its
  own.
- **Not done yet: proving nothing else is downloaded.** Fill the caches once, then build with the
  network off (`podman run --network=none`), `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` and
  `CARGO_NET_OFFLINE=true`.

### Outputs

- **No timestamps in binaries.** clang-cl and lld-link get `/Brepro` (the PE timestamp becomes a
  hash), in the toolchain file for C++ and through Corrosion for the voice DLL.
- **No build paths in binaries.** The source is always at `/src/client-qt` in the container, and
  `CARGO_HOME` is inside the build folder, so the paths that end up in binaries are the same on
  every machine. lld-link's `/pdbaltpath:%_PDB%` makes binaries name their PDB without a folder.
  rustc links from a temporary folder with a random name, which would end up in the voice DLL's
  PDB, so Rust links through `tools/windows/rust-link.sh`, which gives that folder a fixed name.
- **Flags of a fresh configure.** The toolchain file's flags only reach a new CMake cache. After
  changing them, run `clean` first.
- **Times from the commit.** `SOURCE_DATE_EPOCH` and `QT_RCC_SOURCE_DATE_OVERRIDE` are the last
  commit's time, for Qt's resources and the zip. Nothing may use `__DATE__` or `__TIME__` (none
  does today).
- **The zips** (`tools/windows/make_zip.py`) have their files in sorted order, with the commit's
  time and fixed permissions.
- **PDBs** go in the separate symbols zip, kept for crash reports, not shipped.
- **Checking.** Build twice, `clean` in between, and compare the SHA-256 sums that `package`
  prints.

## Order of work

1. Done: the cross build, the release zip, reproducible zips.
2. A first run in the VM that starts and logs in; an icon.
3. Testing in the VM: voice, devices, camera, screen sharing, high DPI.
4. Application audio through process loopback.
5. Notifications.
6. Later: hardware encoding, then an installer and updater (Velopack; its default install folder
   `%LOCALAPPDATA%\<pack id>` must not be `Binguschat`, which holds the user's data).
