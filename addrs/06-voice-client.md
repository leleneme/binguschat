# Voice Client

How the desktop client joins voice channels and what it sends and receives. The
protocol between the client, the guild and LiveKit is in
[Voice and Video](05-voice.md).

## 1. Shape

```
Qt UI ──► core (Coordinator) ──► VoiceEngine (C++) ──► binguschat_voice (Rust)
                ◄── events posted to the coordinator's inbox      LiveKit SDK · libwebrtc
```

- `client-qt/voice/` is the Rust crate `binguschat_voice`, which uses the
  `livekit` crate directly and exposes a C API in `include/binguschat_voice.h`.
  Only plain C types cross it.
- The C API is an opaque `BvEngine*`. Commands are non-blocking and
  thread-safe. Events arrive through one callback, in order, with strings valid
  only during the call; the receiver must not block or call back into the engine
  from it. Decoded remote video frames arrive through a second callback and are
  owned by their receiver.
- The core posts each event to the coordinator's inbox. Video frames never pass
  through the coordinator: the UI pushes captured frames to the engine
  (`bv_push_camera_frame`, `bv_push_screen_frame`) and receives decoded ones
  directly.
- The core gets join tokens from the guild (`POST /api/v1/channels/{id}/voice`)
  and asks for a new one when reconnecting. It keeps what the user wants (camera,
  screen, watched tracks), so a reconnect publishes and subscribes again by
  itself.

## 2. Audio

- The microphone and speakers belong to libwebrtc's audio device module, so
  echo cancellation and gain control see the playout. Device choice is stored by
  name, since device indices are not stable.
- Microphone processing: echo cancellation, gain control, noise suppression
  (RNNoise) and an input gate.
  - Noise suppression is high (default), low (noise kept 15 dB down) or off.
  - The gate is automatic (RNNoise's voice probability ≥ 0.5) or a threshold in
    dBFS from -100 to 0. It stays open 250 ms after the last loud or spoken frame.
- Mute mutes the published microphone track. Deafen disables every remote audio
  track, including ones subscribed later; others still see the sender speaking.
- Every audio track, microphone included, is published as stereo Opus.
- The microphone check (`bv_set_microphone_check`) meters or plays back the
  processed microphone outside a call, and reports its level and gate state
  every 50 ms. The client does not play it back during a call.

## 3. Video

- Tracks are keyed by (member, source), never by track ID.
- Codec: H.264, with VP8 as the SDK's fallback when H.264 cannot be encoded.
- Camera: up to 720p by default (1080p as a setting), sent with simulcast
  (about 180p, 360p and 720p at 30 fps) and dynacast. Frames are scaled down,
  never up.
- Screen (`screen_share`, needs `stream`): one layer marked as screen content,
  scaled down to a chosen height or sent at its own size. The user chooses
  whether to keep resolution or frame rate when bandwidth is short. Default
  bitrate at 30 fps: 3000 kbps up to 720p, 5000 up to 1080p, 8000 up to 1440p,
  12000 beyond; half at 15 fps, 1.5× at 60, at most 12000.
- Application audio (`screen_share_audio`, needs `stream`): sent with the
  screen, from chosen applications or all of them, never this process. It skips
  microphone processing and is Opus at 128 kbps by default, without DTX. If it
  cannot be sent, the screen goes on without it. Captured through PipeWire on
  Linux and WASAPI process loopback on Windows 10 2004 and later.
- Watching: each view asks for a track at a quality (low, medium, high); the
  core subscribes once per track at the highest quality asked for and
  unsubscribes when no view is left. Video is subscribed only while watched, a
  screen's sound only while its screen is, microphones always. At most 10 tracks are
  received at once.
- Screen sound volume (`bv_set_screen_volume`) is per member, 0 to 2.
- Microphone volume (`bv_set_member_volume`) is per member, 0 to 2, and applies as soon as
  that member's microphone is heard. The client keeps it per user (ID issuer and
  subject), not per guild member.

## 4. Platforms and building

- Voice is built on Linux and Windows x86-64 (`BINGUSCHAT_BUILD_VOICE`, ON
  there and OFF elsewhere). Linux needs `clang++` 21 or newer on `PATH`;
  Windows needs clang-cl.
- `livekit` and `webrtc-sys` are vendored under `voice/vendor/` with local
  changes (stereo publishing, RNNoise, the remote track volume); each has a
  `BINGUSCHAT.md` saying how to update it. The libwebrtc archive tag must match
  `BINGUSCHAT_WEBRTC_TAG` in `voice/CMakeLists.txt`; configure checks it.
- On Linux the crate is linked as one object whose symbols are local except
  `bv_*`, so libwebrtc's BoringSSL never replaces the system's libssl. On
  Windows the crate is a DLL with its own static C runtime.
