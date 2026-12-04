# Voice Client

**Project:** Binguschat
**Status:** Voice engine crate built (audio only), used by the client core and the UI; camera and screen are not
**Stack:** LiveKit Rust SDK (`livekit`) in our own C-API crate · Corrosion · prebuilt libwebrtc · Qt Multimedia for the camera
**Scope:** How the desktop client joins voice channels and sends and receives audio, camera and screen. The protocol is in [Voice and Video](05-voice.md).

Everything below was built and run on Linux x64 (GNOME on Wayland, PipeWire,
GCC 16, clang 23, Qt 6.12) against the dev LiveKit 1.13.11 and the dev guild.

## 1. Shape

```
Qt UI ──► core (Coordinator) ──► VoiceEngine (C++, owns BvEngine*)
                │                        │  C API (plain C types only)
                │                        ▼
                │                 binguschat_voice (Rust staticlib)
                │                   livekit 0.12 · libwebrtc (static)
                ◄── events posted to the coordinator's inbox
```

- `client-qt/voice/`: the Rust crate `binguschat_voice`, built as a `staticlib`,
  with a C header `include/binguschat_voice.h`. It uses the `livekit` crate
  directly; LiveKit's `livekit-ffi` and its protobuf messages are not used.
- The C API: an opaque `BvEngine*`; commands are non-blocking, thread-safe
  functions that queue work on the crate's own Tokio runtime (connect,
  disconnect, publish or mute the microphone, devices, camera frames, screen
  start and stop, subscriptions); one event callback
  `void (*)(void* user, const BvEvent*)` with a tagged struct per event
  (connected, disconnected, participants, tracks, active speakers, levels,
  errors) and, once video is added, a separate callback for remote video frames. Strings in events are
  valid only during the call.
- The C++ side translates each event and posts it to the coordinator's inbox,
  like the network thread does. It never blocks in the callback and never calls
  back into the engine from it. The Rust side owns its runtime and every SDK
  thread and never sees Qt. Events are queued and delivered one at a time, in
  order, by one engine thread that holds no lock; `bv_engine_free` joins it.
- Join tokens come from the guild (`POST /api/v1/channels/{id}/voice`) through
  the existing guild requests and are passed to the engine; a new token is asked
  for when reconnecting.
- The engine creates its one `PlatformAudio` on its audio thread right after
  starting, one creation at a time. A connect waits for it first, and the core
  asks for no token until both device lists have come back.

## 2. Who owns what

| Part | Owner | Why |
| --- | --- | --- |
| Microphone and speakers | libwebrtc's audio device module (`livekit::PlatformAudio`) | Capture and playout both run inside webrtc, so echo cancellation (AEC3), noise suppression and gain control get the playout reference. Pushing microphone frames ourselves (`NativeAudioSource`) bypasses that processing. |
| Device lists and choice | `PlatformAudio` (enumerate, select, switch while live) | Linux device IDs are `index:N` and not stable: store the device name and match it again at startup. |
| Level meter before joining | Qt (`QAudioSource`) | The device module has no level API outside a call. |
| Camera | Qt (`QCamera` → `QVideoSink`), frames pushed through the C API | The SDK has no camera capture. Prefer a raw format (YUYV, NV12, I420) at 720p or less; MJPEG needs a decode. Conversion to I420 happens in Rust (libyuv). |
| Screen | libwebrtc's `DesktopCapturer` (xdg-desktop-portal ScreenCast + PipeWire on Wayland, X11 otherwise), with Qt's `QScreenCapture` as a fallback | Verified on GNOME Wayland: the portal picker appears, then 1920×1080 frames flow. While the picker is open the capturer reports "temporary": show it as waiting, not as an error. No system audio from this path. |
| Remote video | Rust delivers I420 planes; the UI copies them into a `QVideoFrame` | Subscribe only while a tile is visible (`set_subscribed`). Viewers start on a lower simulcast layer and step up. |

Mute is muting the published microphone track. Deafen disables the remote
audio tracks (`RemoteAudioTrack::disable`) and disables each new one as it is
subscribed: it is immediate, needs no signalling, and unlike unsubscribing it
does not renegotiate when undone. Others still see the sender as speaking, since
that is decided by the server.

## 3. Building

- Corrosion v0.6.1 through `FetchContent` (tarball + SHA-256) imports the crate
  with `corrosion_import_crate(... LOCKED)`, so Cargo always runs `--locked`.
- `Cargo.toml` pins every direct dependency exactly:
  `livekit = { version = "=0.12.1", default-features = false, features = ["native", "rustls-tls-native-roots"] }`,
  with `glib-main-loop` added for Linux only, plus an exact `tokio`; `futures-util` joins when video frames are consumed.
  `Cargo.lock` is committed.
  `rustls-tls-native-roots` makes the system's trusted certificates (Caddy's
  local CA in dev) work; `glib-main-loop` runs the GLib loop the portal needs.
- libwebrtc is LiveKit's prebuilt release `webrtc-a545de4`:
  `webrtc-linux-x64-release.zip` (156,115,675 bytes, SHA-256
  `2ece73b9a72a2cacd73d0c62ac3a414e202f37885c3c8f49dddb43c1443ac0bd`) on Linux and
  `webrtc-win-x64-release.zip` (114,348,165 bytes, SHA-256
  `862403fcb248c7d8803487e4c22b8821c6130e89100cb9c69be95ef45ff46146`) on Windows, fetched by
  CMake with `URL_HASH` and handed to the crate with
  `corrosion_set_env_vars(... LK_CUSTOM_WEBRTC=<dir>)`, so the crate's build
  script downloads nothing. That tag is a constant inside `webrtc-sys-build`:
  the configure step reads it from the locked crate (`cargo metadata`) and fails
  if it differs from `BINGUSCHAT_WEBRTC_TAG` in `voice/CMakeLists.txt`, so every
  bump updates both.
- Only Linux and Windows x86-64 have an archive wired in. `BINGUSCHAT_BUILD_VOICE`
  defaults to ON there and OFF elsewhere; turning it ON on another platform stops
  the configure with an error naming the option. On Linux the configure also stops
  unless `clang++` on `PATH` is version 21 or newer. The Windows archive is built for
  the MSVC ABI, so Windows needs clang-cl (MinGW stops the configure), and every
  target uses the release C runtime (`/MD`), as Rust and libwebrtc do.
- Panics abort (`panic = "abort"`) in every profile.
- Symbol isolation (Linux only; on Windows libcurl uses Schannel, so the crate's
  library is linked as it is, with the Windows libraries webrtc-sys names): libwebrtc's BoringSSL (and other libraries inside it) define names
  that libssl, libcrypto and others also export, and a definition in the executable
  replaces the shared library's for every caller: libcurl crashed in its first
  certificate check. The crate's archive is therefore linked into one relocatable
  object (`ld -r`, taking only what the C API reaches) whose strong symbols are
  made local except `bv_*` (`objcopy --localize-symbols`); weak ones stay, since
  localizing a merged definition breaks the copies the linker dropped. The result,
  `libbinguschat_voice_isolated.a`, is `binguschat::voice`; the crate's own target
  is not linked directly. Needs binutils and awk.
- Linking: LiveKit, libwebrtc, BoringSSL, rustls, Tokio and the codecs are
  static. Dynamic: the C and C++ runtimes, glib, gobject, gio and libXtst (and
  their dependencies). Corrosion misses glib, gobject, gio and Xtst, so they are
  added with `pkg_check_modules` and recheck after bumps. PulseAudio, ALSA,
  PipeWire, DRM, VA and EGL are loaded at runtime only if present; without them
  a feature degrades instead of the app failing to start.
- C++ libraries: libwebrtc carries its own libc++ under `std::__Cr::`, so it
  cannot clash with GCC's libstdc++. Its C++ glue (`webrtc-sys`) must be built
  with clang ≥ 21 (GCC silently miscompiles libc++'s `trivial_abi`); its build
  script picks clang itself. Never set a plain `CC`/`CXX` for the Cargo build.
  Our C++ only sees `extern "C"` plain types.
- Costs on 24 threads: clean build about a minute (8 CPU-minutes, 1.3 GB peak
  memory); the release binary grows by about 36 MB stripped; a debug build tree
  takes 2–3 GB for the crate alone, 4 GB with libwebrtc's sources (the debug
  static library alone is 541 MB).

Bumping: change the `livekit` version, `cargo update -p livekit --precise …`,
check the libwebrtc tag, update the zip URL and hash, clean build, and run the
audio, camera and screen checks again.

## 4. Risks

1. clang ≥ 21 is required on every build machine.
2. `livekit` is pre-1.0 and changes between minor versions; `PlatformAudio` is
   recent. Pin exactly and bump deliberately.
3. libwebrtc bundles FFmpeg and OpenH264: review licences and patents before
   distributing statically linked builds.
4. Echo cancellation quality is not measured yet; the ADM talks to PulseAudio
   or PipeWire's PulseAudio service only.
5. Screen frames are copied through the CPU as BGRA; 4K at 30 fps will be heavy.
   Portal callbacks may run on GLib's thread or Qt's: keep them short.
6. Only Linux x64 was tried. Windows and macOS need other libwebrtc archives and
   toolchains.
