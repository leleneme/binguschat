# webrtc-sys 0.3.55, patched

The libwebrtc bindings as published on crates.io, with RNNoise in place of libwebrtc's noise
suppression on the microphone:

- `rnnoise/`: xiph's RNNoise 0.2 (BSD-3, see `rnnoise/COPYING`), only the library sources and the
  default model. `build.rs` compiles it optimized even in debug builds.
- `src/noise_suppressor.cpp`: a `webrtc::CustomProcessing` that runs RNNoise after echo
  cancellation and gain control. It works at 48 kHz only and leaves other rates untouched.
- `src/peer_connection_factory.cpp`: the audio processing is built with a 48 kHz internal rate and
  the RNNoise step, and the device track turns libwebrtc's noise suppression off.

Audio pushed through a `NativeAudioSource` (screen audio) never passes through this processing.

To update: copy the new release over this directory, keep this file, `rnnoise/`,
`include/livekit/noise_suppressor.h` and `src/noise_suppressor.cpp`, and apply the changes to
`build.rs` and `src/peer_connection_factory.cpp` again (each is marked "Binguschat").
