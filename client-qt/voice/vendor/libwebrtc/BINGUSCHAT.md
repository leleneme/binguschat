# libwebrtc 0.4.2, patched

LiveKit's Rust wrapper of webrtc-sys as published on crates.io, with one addition:
`RtcAudioTrack::set_volume` (in `src/audio_track.rs` and `src/native/audio_track.rs`), the playback
volume of a remote track, which the voice engine uses for screen audio. It calls the
`AudioTrack::set_volume` added to the vendored webrtc-sys.

To update: copy the new release over this directory, keep this file, and apply the change again
(marked "Binguschat").
