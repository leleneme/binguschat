// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

//! Application audio is captured on Linux only so far.

pub const RATE: u32 = 48000;
pub const CHANNELS: u32 = 2;
pub const FRAME_SAMPLES: usize = (RATE / 100 * CHANNELS) as usize;

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct App {
    pub key: String,
    pub name: String,
    pub icon: String,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Selection {
    All,
    Apps(Vec<String>),
}

pub type AppsCallback = Box<dyn Fn(Vec<App>) + Send>;
pub type FrameCallback = Box<dyn FnMut(&[i16]) + Send>;

pub struct AppAudio;

impl AppAudio {
    pub fn start(_apps: AppsCallback, _frames: FrameCallback) -> Result<AppAudio, String> {
        Err("application audio is not supported on this system".into())
    }

    pub fn watch(&self, _watching: bool) {}

    pub fn capture(&self, _selection: Option<Selection>) {}
}
