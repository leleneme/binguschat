// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

//! Application audio is not captured on this system.

use super::{AppsCallback, FrameCallback, Selection};

pub struct AppAudio;

impl AppAudio {
    pub fn start(_apps: AppsCallback, _frames: FrameCallback) -> Result<AppAudio, String> {
        Err("application audio is not supported on this system".into())
    }

    pub fn watch(&self, _watching: bool) {}

    pub fn capture(&self, _selection: Option<Selection>) {}
}
