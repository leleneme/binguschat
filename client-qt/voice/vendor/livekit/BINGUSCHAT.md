# livekit 0.12.1, patched

The LiveKit Rust SDK as published on crates.io, with one change: `prepare_publish` in
`src/room/participant/local_participant.rs` marks every audio track as stereo (`TF_STEREO`, and the
deprecated `stereo` flag), so the server negotiates stereo Opus. Released versions up to 0.12.2 have
no way to ask for it.

To update: copy the new release over this directory, keep this file, and apply the change again.
