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
  microphone and the speakers. It knows nothing about LiveKit. Its C API is
  `include/binguschat_voice.h`; only plain C types cross it.
- Commands are non-blocking, thread-safe and take effect in order. Events arrive
  through one callback, in order, with strings valid only during the call; the
  receiver must not block or call back into the engine from it.
- What the user wants (mute, deafen, volumes, devices) is kept in the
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

Camera, screen sharing, application audio, watching video and the microphone
check are refused by the core (`voice_unsupported`, `not_available`). It still
lists who shares a camera or screen.

## 4. Platforms and building

- Voice is built on Linux x86-64 (`BINGUSCHAT_BUILD_VOICE`, ON there and OFF
  elsewhere), with Clang 21 or newer.
- libwebrtc is LiveKit's prebuilt archive, pinned in `voice/CMakeLists.txt`. It
  is built with its own libc++, so the engine is too, while the rest of the
  client uses the system's libstdc++.
- RNNoise 0.2 is fetched the same way, with the changes in `voice/patches/` applied.
- The engine is linked into one object whose only global symbols are `bv_*`.
  The archive's BoringSSL and C++ runtime would otherwise replace the system's
  libssl, libcrypto and libstdc++.
