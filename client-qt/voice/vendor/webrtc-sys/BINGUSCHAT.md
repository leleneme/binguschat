# webrtc-sys 0.3.55, patched

The libwebrtc bindings as published on crates.io, with a capture step of our own on the
microphone in place of libwebrtc's noise suppression:

- `rnnoise/`: xiph's RNNoise 0.2 (BSD-3, see `rnnoise/COPYING`), only the library sources and the
  default model, plus `rnnoise_set_gain_floor` (in `src/denoise.c` and `include/rnnoise.h`, marked
  "Binguschat"), which limits how much noise is removed. `build.rs` compiles it optimized even in
  debug builds.
- `src/capture_processor.cpp`: a `webrtc::CustomProcessing` after echo cancellation and gain
  control: RNNoise at the chosen strength, the input sensitivity gate, and the level report. Its
  settings and level are plain C functions (`binguschat_capture_*`) the voice crate calls. It
  also builds the audio processing, at a 48 kHz internal rate, and keeps it so echo cancellation
  can be turned off while the microphone is played back locally.
- `src/peer_connection_factory.cpp`: the factory uses that audio processing, and the device track
  turns libwebrtc's noise suppression off.
- `src/adm_proxy.cpp` and `include/livekit/adm_proxy.h`: `AdmProxy::Terminate` does nothing.
  Otherwise closing the last peer connection terminates the platform audio device for good, and
  the next connection, a call or the microphone check, has no microphone or speakers. `Init`
  keeps the chosen devices: the voice engine selects the defaults right after it, whenever the
  first peer connection opens.

- `src/audio_track.cpp`, `src/audio_track.rs` and `include/livekit/audio_track.h`:
  `AudioTrack::set_volume`, the playback volume of a remote track (screen audio's volume).

- `src/ffmpeg/`, `ffmpeg/`, `src/video_encoder_factory.cpp` and `src/video_decoder_factory.cpp`: a
  hardware H.264 encoder and decoder on FFmpeg, on Linux and Windows x86-64 (`USE_FFMPEG_VIDEO_CODEC`, set in `build.rs`). It tries
  `h264_nvenc` then `h264_vaapi` on Linux and `h264_mf` on Windows, each in low-latency CBR with
  no B-frames. When no encoder
  opens (or one stops working), libwebrtc's software fallback wrapper switches that instance to
  OpenH264, which also covers NVENC's session limit on the second and third simulcast layer.
  FFmpeg is never linked, because libwebrtc contains its own FFmpeg symbols: `ffmpeg_library.{h,cpp}`
  loads `libavcodec.so.63` and `libavutil.so.61` (`avcodec-63.dll` and `avutil-61.dll` next to the
  executable on Windows) with `dlopen` or `LoadLibraryW` and exposes the functions as pointers,
  for a decoder to reuse. `ffmpeg/include/` holds only the FFmpeg n9.1 headers they need, copied
  unchanged (LGPL 2.1, see `ffmpeg/LICENSE.md`); they must come from the same major versions as
  the libraries. The decoder (`h264_decoder_impl.{h,cpp}`, `ffmpeg_decoder_factory.{h,cpp}`) runs
  FFmpeg's `h264` decoder in low-delay mode on a hardware device, CUDA then VA-API on Linux and
  D3D11VA on Windows, and outputs NV12 frames. With no device it fails `Configure` so that the
  software fallback wrapper uses libwebrtc's own decoder at once, which also takes over when the
  hardware decoder fails. The factory is added in
  `src/video_decoder_factory.cpp`, which also lists the internal H.264 formats only when no
  factory has them already. `src/video_encoder_factory.cpp`, `src/video_decoder_factory.cpp` and
  `build.rs` are marked "Binguschat".

- The upstream VA-API and NVIDIA (NvCodec) video codecs are removed, FFmpeg replaces them: `src/vaapi/`,
  `src/nvidia/`, `src/lazy_load_deps_for/vaapi` and `src/lazy_load_deps_for/nvidia`, their blocks in
  `build.rs` (libva and CUDA probes), their uses in the two factories (including
  `LIVEKIT_PREFERRED_HW_ENCODER`), their stubs in `src/lazy_load_deps_for/generate_implibs.sh`, and
  the benchmarks in `test/` that built them. The `Nvenc` and `Vaapi` values of `VideoEncoderBackend`
  stay in the bridge so the Rust API is unchanged, but no factory uses them.

Audio pushed through a `NativeAudioSource` (screen audio) never passes through this processing.

To update: copy the new release over this directory, delete `src/vaapi`, `src/nvidia`,
`src/lazy_load_deps_for/vaapi` and `src/lazy_load_deps_for/nvidia` again, keep this file, `rnnoise/`, `ffmpeg/`, `src/ffmpeg/`,
`include/livekit/capture_processor.h` and `src/capture_processor.cpp`, and apply the changes to
`build.rs`, `src/video_encoder_factory.cpp`, `src/video_decoder_factory.cpp`, `src/peer_connection_factory.cpp`, `src/adm_proxy.cpp`, `src/audio_track.cpp`,
`src/audio_track.rs`, `include/livekit/adm_proxy.h` and `include/livekit/audio_track.h` again (each
is marked "Binguschat", except the one line in `src/audio_track.rs`).
