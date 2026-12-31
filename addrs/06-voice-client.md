# Voice Client

How the desktop client joins voice channels and what it sends and receives. The
protocol between the client, the guild and LiveKit is in
[Voice and Video](05-voice.md).

## 1. Shape

```
Qt UI ──► core (Coordinator) ──► Room ──► LiveKit signaling (WebSocket)
                                  └────► binguschat_voice (C API) ──► libwebrtc
```

- `core` speaks LiveKit's protocol itself. The room runs on the coordinator's
  thread; what the socket and the engine report arrives through the
  coordinator's inbox.
- `client-qt/voice/` is the media engine: one WebRTC connection at a time, the
  microphone, the speakers and the video codecs. It knows nothing about LiveKit. Its C API is
  `include/binguschat_voice.h`; only plain C types cross it.
- Commands are non-blocking, thread-safe and take effect in order. Events arrive
  through one callback, in order, with strings valid only during the call; the
  receiver must not block or call back into the engine from it.
- Video frames skip the coordinator. The UI pushes captured frames into a
  `VideoInput` and takes the newest received one from a `VideoFeed`, on any
  thread.
- What the user wants (mute, deafen, volumes, devices, videos) is kept in the
  coordinator only.

## 2. Joining

- The core gets join tokens from the guild (`POST /api/v1/channels/{id}/voice`).
- It uses LiveKit's single-connection mode, `/rtc/v1`: the client always offers
  and the server answers. A server without it is refused with a clear error.
  LiveKit 1.13.11 is the version tested.
- Every lost connection is handled the same way: a new token, then a new join,
  with growing waits, for up to a minute. An interrupted connection gets 10
  seconds to recover by itself first. The call ends at once when the member was
  removed, joined from another device, or is refused a new token.

## 3. Audio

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
- Every audio track is stereo Opus with retransmissions.
- Microphones are always subscribed. Their volume is per member, 0 to 2, and
  applies as soon as that member is heard. The client keeps it per user (ID
  issuer and subject), not per guild member.

## 4. Video

- Sent as H.264 (constrained baseline), or VP8 when the server lacks it.
  Received as H.264, VP8, VP9 or AV1. On Linux the screen is encoded on the GPU
  (NVENC or VA-API, through FFmpeg) when it can be, unless `SetHardwareEncoding`
  turned it off; the rest is in software.
- The camera is sent at up to 1280x720 and 30 fps, in three sizes (full, half
  and a quarter) with rids `f`, `h` and `q`. The screen is sent in one size, at
  the chosen height, frame rate and bitrate, and at most 9,437,184 pixels.
- Only the sizes somebody watches are encoded, as LiveKit reports them
  (`SubscribedQualityUpdate`); with no viewers nothing is.
- Videos are received only while watched, at the highest quality any view asks
  for.

## 5. Sound of a shared screen

- What other applications play, mixed, as one more track (`SCREEN_SHARE_AUDIO`):
  stereo Opus at 6 to 510 kbps (128 by default), without voice processing or DTX.
  Mute does not affect it.
- The user shares every application or chosen ones, also those that start playing
  later. The client's own playback is never included. On Linux it is captured
  through PipeWire.
- It stops with the screen. When it cannot be captured or published, the screen
  goes on without it and `VoiceFailed` says `screen_audio_failed`.
- It is received only while that member's screen is watched, at its own volume per
  member, 0 to 2.

## 6. Microphone check

- `CheckMicrophone` reports the microphone's level every 50 ms, after noise
  suppression, and whether the gate is open. It works in and outside a call.
- Listening also plays the microphone back, without echo cancellation, so it is
  only for outside a call (`in_call`). Joining one leaves the level only.

## 7. Platforms and building

- Voice is built on Linux and Windows x86-64 (`BINGUSCHAT_BUILD_VOICE`, ON there
  and OFF elsewhere), with Clang 21 or newer.
- libwebrtc is LiveKit's prebuilt archive, pinned in `voice/CMakeLists.txt`. On
  Linux it is built with its own libc++, so the engine is too, while the rest of the
  client uses the system's libstdc++.
- RNNoise 0.2 is fetched the same way, with the changes in `voice/patches/` applied.
- On Windows the engine is a DLL that exports only `bv_*`.
- On Linux the engine is linked into one object whose only global symbols are `bv_*`.
  The archive's BoringSSL and C++ runtime would otherwise replace the system's
  libssl, libcrypto and libstdc++.
