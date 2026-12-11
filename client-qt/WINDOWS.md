# Windows: porting and building

Notes on the Windows x86-64 client: how it differs from Linux, what is still missing, and how to
build it reproducibly. Releases are a zip of the program for now; an installer and an updater come
later.

The client cross-compiles from Linux into a release zip (see "Cross-compiling from Linux"), but it
has not run on Windows yet. Statements about Windows behavior that were not tried are marked
"verify".

## State of the code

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
- **Private files** (`core/src/private_files.cpp`). On Linux, the data folder and the files with
  tokens are made owner-only with `0700` and `0600`. On Windows, they get a protected ACL that
  grants access only to the user's SID. The folder's ACL is inherited, so SQLite's `-wal` and
  `-shm` files are covered too.
- Screen and window capture, and the camera, go through Qt Multimedia, which has Windows
  backends.
- **Application audio in screen sharing** uses WASAPI process loopback
  (`voice/src/app_audio/wasapi.rs`), where Linux uses PipeWire (`linux.rs`). Both share the mixer
  in `mixer.rs`.
  - "All applications" is one stream that excludes our own process tree.
  - Chosen applications are one stream per process, including its children, mixed together.
  - The list comes from each output device's audio sessions. Names come from the executable's
    `FileDescription`, or its file name. Icons are taken from the executable
    (`SHDefExtractIconW` in `ui/src/quick.cpp`).
  - Process loopback needs Windows 10 version 2004 (build 19041) or newer. On older builds the
    screen share dialog shows the option as unavailable.
- **Hardware video** goes through FFmpeg (`voice/vendor/webrtc-sys/src/ffmpeg`), loaded at runtime
  from the `avcodec-63.dll` and `avutil-61.dll` Qt ships: H.264 encoding with `h264_mf` (Media
  Foundation) and decoding with D3D11VA. Without a usable GPU, libwebrtc's software H.264 is used.
- **Desktop notifications** are WinRT toasts (`ui/src/notifications_windows.cpp`). The app
  registers its AppUserModelID under `HKCU\Software\Classes\AppUserModelId\Binguschat`, so it
  needs no Start Menu shortcut. A toast shows the sender's avatar, and clicking it opens the
  channel while the app is running.
- The patched `webrtc-sys` (`voice/vendor/webrtc-sys/BINGUSCHAT.md`) is not Linux-specific:
  - RNNoise and the capture step;
  - the audio device proxy keeping the chosen devices (it handles both the index and the Windows
    default-device overloads);
  - `Terminate` doing nothing.

## Missing

- **An icon.** The repository has none yet. Once it does, add an `ICON` line to
  `ui/src/binguschat.rc.in` (a `.ico` with 16 to 256 px sizes), so Explorer, the taskbar, Alt-Tab
  and toasts show it.
- **NVENC, AMF and Quick Sync on Windows.** Qt's FFmpeg has only Media Foundation for encoding, so
  quality and latency depend on the GPU vendor's Media Foundation encoder. An FFmpeg build of our own
  with NVENC and AMF would fix that.
- **Preselecting a shared window's audio**, as Discord does: when a window is shared, select its
  process's audio (`GetWindowThreadProcessId` on the captured window).
- **Toast clicks when the app is closed.** They would need a COM activator, which fits better once
  an installer creates a Start Menu shortcut.

### Things to check in the first runs

- **Application audio.**
  - That the list shows the applications that are playing, with their names and icons.
  - That the other side hears them, and never hears the call itself.
  - That 48 kHz float stereo works without conversion problems (`AUTOCONVERTPCM`).
- **Notifications.** That toasts show, group, and open the right channel.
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

A Windows machine is needed to run and test the zip, and for a native build if the cross build
ever gets something wrong. Running the zip needs Windows 10 or newer and nothing installed. Nothing
below needs the Microsoft Store or winget.

Application audio needs Windows 10 version 2004 or newer. An "N" edition of Windows needs the
Media Feature Pack for the camera.

For a native build:

- 100 GB of disk or more, 16 GB of RAM.
- **Developer Mode** (Settings → Update & Security → For developers). Configuring links
  `compile_commands.json` with a symlink, which needs it.
- **Long paths**, in an administrator prompt:
  ```
  reg add HKLM\SYSTEM\CurrentControlSet\Control\FileSystem /v LongPathsEnabled /t REG_DWORD /d 1 /f
  ```
- A Windows Defender exclusion for the source and build folders; builds are much slower without
  one.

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
| Qt 6.12.1, MSVC 64-bit | The Qt online installer (needs a Qt account) | Modules: Qt Multimedia, Qt Shader Tools; Qt SVG and Qt Quick if offered separately. Debug symbols are optional. |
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

1. Done: the cross build, the release zip, reproducible zips, application audio, notifications.
2. A first run on Windows that starts and logs in; an icon.
3. Testing on Windows: voice, devices, camera, screen sharing, application audio, notifications,
   high DPI.
4. Later: an installer and updater (Velopack; its default install folder
   `%LOCALAPPDATA%\<pack id>` must not be `Binguschat`, which holds the user's data).
