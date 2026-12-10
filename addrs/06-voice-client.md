# Voice Client

**Project:** Binguschat
**Status:** Voice engine crate built and used by the client core and the UI; camera and screen sharing in the core and the UI (§5), with application audio on Linux and Windows
**Stack:** LiveKit Rust SDK (`livekit`) in our own C-API crate · Corrosion · prebuilt libwebrtc · Qt Multimedia for the camera and screen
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
| Microphone and speakers | libwebrtc's audio device module (`livekit::PlatformAudio`) | Capture and playout both run inside webrtc, so echo cancellation (AEC3) and gain control get the playout reference; noise suppression is RNNoise (§5). Pushing microphone frames ourselves (`NativeAudioSource`) bypasses that processing. |
| Device lists and choice | `PlatformAudio` (enumerate, select, switch while live) | Linux device IDs are `index:N` and not stable: store the device name and match it again at startup. |
| Microphone check (level and listening) | The crate: two connections in the process carry the microphone, and the capture step reports its level | webrtc processes the microphone only while something sends it, so the level the gate sees is measured there, in a call or not (§5). |
| Camera | Qt (`QCamera` → `QVideoSink`), frames pushed through the C API | The SDK has no camera capture. Prefer a raw format (YUYV, NV12, I420) at 720p or less; MJPEG needs a decode. Conversion to I420 happens in Rust (libyuv). |
| Screen | Qt (`QScreenCapture`, `QWindowCapture`), frames pushed like the camera's | Qt handles the system picker and permissions (the xdg-desktop-portal and PipeWire on Wayland, where Qt lists no windows). Verified on GNOME Wayland: 1920x1080 BGRX frames. libwebrtc's `DesktopCapturer` was verified there too but is not used. |
| Application audio | The crate, through PipeWire (`pipewire` crate) on Linux and WASAPI process loopback (`windows` crate) on Windows, mixed and pushed to a `NativeAudioSource` | Neither Qt nor the screen portal captures sound. Not on macOS yet. |
| Remote video | Rust hands over the decoded I420 frame itself; the UI uploads its planes | Subscribe only while a tile is visible. Viewers start on a lower simulcast layer and step up. |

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
  the MSVC ABI, so Windows needs clang-cl (MinGW stops the configure).
- On Windows the crate is a DLL, `binguschat_voice.dll`, next to the executable.
  LiveKit's libwebrtc is built with the static C runtime (`/MT`, Chromium's
  default) and Qt with the DLL one (`/MD`), and the MSVC linker refuses to mix
  them in one binary. So the crate links the static runtime
  (`-Ctarget-feature=+crt-static`) into its DLL, and only the `bv_*` C API, which
  passes no C++ objects or memory owned by the other side, crosses into the
  executable.
- Panics abort (`panic = "abort"`) in every profile.
- Symbol isolation (Linux only; on Windows the DLL keeps libwebrtc's names to
  itself): libwebrtc's BoringSSL (and other libraries inside it) define names
  that libssl, libcrypto and others also export, and a definition in the executable
  replaces the shared library's for every caller: libcurl crashed in its first
  certificate check. The crate's archive is therefore linked into one relocatable
  object (`ld -r`, taking only what the C API reaches) whose strong symbols are
  made local except `bv_*` (`objcopy --localize-symbols`); weak ones stay, since
  localizing a merged definition breaks the copies the linker dropped. The result,
  `libbinguschat_voice_isolated.a`, is `binguschat::voice`; the crate's own target
  is not linked directly. Needs binutils and awk.
- Linking: LiveKit, libwebrtc, BoringSSL, rustls, Tokio and the codecs are
  static. Dynamic: the C and C++ runtimes, glib, gobject, gio, libXtst and
  libpipewire (and their dependencies). Corrosion misses them, so they are
  added with `pkg_check_modules` and recheck after bumps. PulseAudio, ALSA,
  DRM, VA and EGL are loaded at runtime only if present; without them a feature
  degrades instead of the app failing to start. libpipewire is linked, so the
  app needs it to start (every current Linux desktop has it).
- libwebrtc carries weak stand-ins for PipeWire's functions, which call through
  pointers it fills only when it loads PipeWire for its own screen capture; left
  as they are, they take the place of the real functions and the first call
  crashes. The isolation step makes them local in `pipewire_stubs.o` before
  combining, so libwebrtc's calls and the engine's go to libpipewire.
- C++ libraries: libwebrtc carries its own libc++ under `std::__Cr::`, so it
  cannot clash with GCC's libstdc++. Its C++ glue (`webrtc-sys`) must be built
  with clang ≥ 21 (GCC silently miscompiles libc++'s `trivial_abi`); its build
  script picks clang itself. Never set a plain `CC`/`CXX` for the Cargo build.
  Our C++ only sees `extern "C"` plain types.
- Costs on 24 threads: clean build about a minute (8 CPU-minutes, 1.3 GB peak
  memory); the release binary grows by about 36 MB stripped; a debug build tree
  takes about 2 GB for the crate alone and 6 GB for the whole client (the debug
  static library alone is 350 MB). Debug builds keep full debug info for the
  crate only, line tables for its dependencies, and build without incremental
  compilation: with full debug info everywhere the tree passed 12 GB.

Bumping: change the `livekit` version, copy the new releases over
`voice/vendor/livekit` and `voice/vendor/webrtc-sys` and apply the stereo and
RNNoise changes again (§5), `cargo update -p livekit --precise …`, check the libwebrtc tag, update the zip URL and hash, clean build, and run the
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
6. Only Linux x64 was tried. Windows x64 builds (cross-compiled, see
   `client-qt/WINDOWS.md`) but has not run yet; macOS needs another libwebrtc
   archive and toolchain.

## 5. Video

Decided before building it (camera first; screen sharing follows the same path):

- **Frames never pass through the coordinator.** Commands (camera on, watch a
  track) and events (tracks, state, codecs) take the actor path like audio;
  frames go straight between the engine and the UI. Camera frames: the UI maps
  Qt's frame and pushes its planes (`bv_push_camera_frame`); the only copy is
  the conversion to I420 inside that call. Received frames: the engine hands
  over the decoded frame itself (`BvVideoFrame`, freed by its receiver) to a
  feed per track that keeps only the newest one and drops the rest.
- **The core keeps what the user wants; the engine catches up.** The camera
  choice and the watched tracks live in the core (and, for the session, in the
  engine), so a reconnect or a new token publishes and subscribes again without
  the UI replaying anything.
- **Codec: H.264 first, VP8 as the fallback.** Every hardware encoder in the
  pinned `webrtc-sys` 0.3.55 is H.264 (VA-API on Linux; NVIDIA H.264, H.265 and
  AV1 when built with the CUDA headers). On Windows the crate has no hardware
  path, so encoding is software there for now. Software H.264 is OpenH264.
- **Camera: simulcast with dynacast.** Three layers derived from the largest
  (720p by default: about 180p, 360p and 720p at 30 fps); the server pauses
  layers nobody receives, so a camera shown only as small tiles encodes only the
  small layer. 1080p is a setting, worth it with a hardware encoder.
  Verified against the dev LiveKit: the prebuilt libwebrtc encodes H.264 with
  OpenH264 (software, reported as `SimulcastEncoderAdapter (OpenH264, ...)`) and
  decodes it with FFmpeg; neither is hardware. The SDK publishes VP8 by itself
  when H.264 cannot be encoded, so the crate always asks for H.264. Layers are
  1280x720, 640x360 and 320x180; frames larger than the largest layer are scaled
  down, never up.
- **Watching:** tracks are keyed by (member, source), never by track ID. Each
  view watches at a quality; the core subscribes once per track at the highest
  quality asked for and unsubscribes when no view is left. Video is subscribed
  only while watched, and a screen's sound only while the screen is; microphones
  always. At most 10 tracks are received at once.
- **Screen sound volume** (`bv_set_screen_volume`): per member, 0 to 2 (200%),
  kept until the app quits; muting in the UI sets 0 and keeps the chosen volume.
  It is the remote track's own volume in libwebrtc (`RemoteAudioSource`), which
  the published `libwebrtc` crate does not expose: the crate is vendored with
  `RtcAudioTrack::set_volume` added (`voice/vendor/libwebrtc/BINGUSCHAT.md`).
- **Frame buffers:** libwebrtc keeps a captured buffer after the call returns and
  offers no pool, so each pushed frame is converted into one new I420 buffer (with
  libyuv's own entry points, since the crate's helpers assert on plane sizes a
  borrowed frame may not have); only scaling a non-I420 frame uses a scratch area
  that is kept between frames. Received I420 frames are handed over as decoded.
- **No stats:** which codec and implementation are in use is not reported. The
  SDK panics on stats it cannot parse (`get_stats` of `RtpSender` and
  `RtpReceiver` in libwebrtc 0.4.2 unwrap their JSON, which fails on real
  calls), and the crate aborts on panics, so the engine never asks for stats.
- **In the UI:** a voice channel opens in a tab, like a text channel, as a grid of
  16:9 tiles, one per member, sized to fill the tab. A tile shows the member's
  camera or, while it is off, their avatar. Tiles draw with QRhi, uploading the
  I420 planes and converting to RGB in a shader. A tab watches cameras only
  while it is on screen, at the smallest layer that looks sharp at the tile's
  size in device pixels (LOW up to 400 wide, MEDIUM up to 800, HIGH beyond). The
  user's own tile shows the captured frame mirrored, without going through the
  call. The camera is Qt's default one, in the fastest format up to 720p; formats
  the call cannot take (most webcams send JPEG) are decoded once, for both the
  call and the user's tile. A camera that fails or is unplugged turns the
  camera off with a notice.
- **Screen sharing** takes the camera's path with its own input
  (`bv_push_screen_frame`) and track (the `screen_share` source, needing the
  channel's `stream` permission). It is sent as one layer, without simulcast,
  at a chosen bitrate, and marked as screen content. Larger frames are scaled
  down to the chosen height keeping their aspect (never up); "Source" sends the
  screen's own size. "Clearer text" keeps the resolution and drops frames when
  the encoder or network cannot keep up; "Smoother motion" keeps the frame rate.
  The automatic bitrate follows the height sent, at 30 fps: 3000 kbps up to
  720p, 5000 up to 1080p, 8000 up to 1440p, 12000 beyond; half at 15 fps and one
  and a half times at 60, at most 12000. Verified against the dev LiveKit: 720p
  arrives at 1280x720 and about 29 fps, the screen's own size at 1920x1080.
- **Sharing in the UI:** the share button (call bar and call view) starts the
  capture first. On Wayland the system's picker opens, and the dialog shows once
  something is picked; elsewhere a "Share" dropdown under the preview lists the
  screens and windows. The dialog (QML, `ScreenShareWindow.qml`) shows a live
  preview on the left ("Waiting for the picture…" until the first frame) and the
  choices on the right, as segmented controls: resolution (720p, 1080p, 1440p,
  Source, with the source's size beside the heading), frame rate (15, 30, 60)
  and what to keep when the connection is short (Clearer text by default, or
  Smoother motion, with a line saying what each does). Then a switch for
  application audio over the list of applications ("All applications" first;
  a chosen one that stopped playing stays listed as Silent) and, under
  Advanced, the video bitrate (a number in kbps, or Automatic) and the audio
  bitrate. Go Live waits for the first frame. Going live sends what is previewed;
  cancelling stops the capture, and so does the system's own control to stop
  sharing. A shared screen is a tile beside its member's, like any other; the
  sharer's own tile shows the capture without going through the call. Others'
  screens show a Watch Stream button until the user chooses to watch, and stay
  watched until the user stops, the share ends or the call ends. Any tile can be
  pinned by clicking it: it fills the room above, the others sit in a strip
  below. Over a watched screen, while the mouse is on it: the sound's volume
  (the speaker mutes it), Pop Out, Full Screen and Stop Watching. A popped-out
  screen is a window of its own that stays on top (QML, `ScreenWindow.qml`, with
  the call view's `ScreenControls.qml`: volume and full screen), its controls
  fading in while the mouse moves and out 2.5 s after it stops unless it rests
  on them (full screen also hides the pointer then); a double click toggles
  full screen; full screen is that window filling the screen,
  and leaving it returns the screen to the call, or to its window if it had one.
- **Application audio** (`bv_watch_shareable_apps`, `bv_set_screen_audio`): the
  crate watches PipeWire's playback streams on a thread of its own and lists the
  applications playing, merging each stream's properties with its client's
  (native PipeWire clients keep the process there), one entry per binary or
  name. This process and other instances of the same binary are never listed or
  captured, so a call is never heard twice. Each chosen stream gets a capture
  stream aimed at it (`target.object`), converted by PipeWire to 48 kHz stereo
  floats; they are mixed into 10 ms frames once every stream still playing has
  one (a stream silent for 200 ms is no longer waited for, and one lagging by
  100 ms is filled with silence). "All applications" also takes those that start
  later; streams that come back are captured again. On Windows (10 version
  2004 and later, where process loopback exists) the list is the audio sessions
  of every output device, one entry per program file, named by the program's
  description and shown with its icon; a chosen application is each of its
  processes with a session, captured with its child processes; "All
  applications" is one capture of everything but this process and its
  children. The engine converts each to 48 kHz stereo floats, mixed as above;
  the sessions are looked at again every second. Not yet run on Windows. The mix goes to a
  `NativeAudioSource` without echo cancellation, noise suppression or gain
  control, published as the `screen_share_audio` source with the screen (Opus,
  128 kbps by default, no DTX). It needs the channel's `stream` permission; if it
  cannot be sent the screen goes on without it. Verified against the dev
  LiveKit: a tone from another application reaches the other side in stereo
  (440 Hz on the left and 660 Hz on the right arrive apart). The dialog lists "All
  applications" (the default), then each application playing with its icon; a
  chosen one stays listed after it stops playing.
- **Stereo:** every audio track, the microphone included, is published as
  stereo. The server negotiates stereo Opus only for tracks marked `TF_STEREO`
  in the add track request, libwebrtc encodes mono otherwise, and the SDK (up
  to 0.12.2) cannot ask for it. So the crate builds `livekit` 0.12.1 from
  `voice/vendor/livekit` (`[patch.crates-io]`), changed only in
  `prepare_publish` to mark audio tracks stereo; `BINGUSCHAT.md` there says
  how to update it. A mono microphone sent as stereo costs little: Opus codes
  matching channels together.
- **Noise suppression: RNNoise.** libwebrtc's own suppressor leaves much of the
  noise through, so the crate builds `webrtc-sys` 0.3.55 from
  `voice/vendor/webrtc-sys`, with xiph's RNNoise 0.2 (BSD-3) as a capture step
  after echo cancellation and gain control, and libwebrtc's suppression off.
  Audio is processed at 48 kHz (libwebrtc defaults to 32 kHz) since RNNoise
  takes 480-sample frames at that rate; other rates pass through untouched.
  RNNoise is compiled optimized even in debug builds and costs under 1% of a
  core. Only the microphone goes through it: screen audio is pushed through a
  `NativeAudioSource`, which skips the processing. Verified against the dev
  LiveKit with speech over pink noise through a virtual source: the noise-only
  stretches arrive at about -97 dBFS (they leave at -36), the speech intact.
  `BINGUSCHAT.md` there says how to update it. RNNoise adds 10 ms: it works on
  overlapping windows, so its output lags one frame behind.
- **Noise suppression strength:** high (the default), low or off
  (`bv_set_noise_suppression`). Low keeps noise 15 dB down instead of removing
  it, through a lowest band gain added to RNNoise (`rnnoise_set_gain_floor`):
  more natural on hard noise. Off leaves the audio untouched. Measured through a
  virtual source with pink noise at -36 dBFS: high sends the noise-only parts at
  -100, low at -45, off at -30 (gain control raises the level), and speech
  around -10 in all three.
- **Input sensitivity:** a gate after RNNoise (`bv_set_input_sensitivity`).
  Automatic (the default) lets through what RNNoise's voice probability calls
  speech (0.5 or more, run on a copy when suppression is off); otherwise frames
  at or above a threshold in dBFS, from -100 (everything) to 0. It stays open
  250 ms after the last loud or spoken frame, so word endings and short pauses
  are kept, and opens and closes with a 10 ms fade. Keyboards and clicks are
  what it leaves out; noise between words is RNNoise's job.
- **Microphone check:** `bv_set_microphone_check` meter or listen, for the
  settings. The microphone goes through a sending and a receiving connection in
  this process, encoded with Opus like a call's; the meter mutes the received
  track, listening plays it on the chosen output. The capture step reports the
  loudest level before the gate and whether the gate opened, every 50 ms
  (`BV_EVENT_MICROPHONE_LEVEL`). Listening turns echo cancellation off once the
  audio flows, since it would take the played back microphone for echo (it
  cut the input in bursts, and RNNoise took the result for speech); a call that
  starts sending turns it on again, and the client refuses to listen during a
  call.
- **Audio device lifetime:** webrtc's voice engine starts with the first peer
  connection and stops with the last, a call's or the check's. Each start
  selects the default devices and each stop terminates the audio device, so
  the patched `webrtc-sys` keeps the chosen devices across a start and ignores
  the stop; the device lives as long as the engine.
- **Later:** application audio on macOS (ScreenCaptureKit); an FFmpeg-backed encoder factory in a
  `webrtc-sys` fork (NVENC, AMF, QuickSync, Media Foundation on Windows, VA-API
  on Linux) keeps simulcast and gives Windows hardware encoding. Until then
  encoding is software (OpenH264), so 1440p or the screen's own size at 60 fps
  may be heavy.
