// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

//! What other applications play: the list of those playing, and their sound mixed into 10 ms
//! stereo frames.

#[cfg(target_os = "linux")]
mod linux;
#[cfg(any(target_os = "linux", windows))]
mod mixer;
#[cfg(not(any(target_os = "linux", windows)))]
mod unsupported;
#[cfg(windows)]
mod wasapi;

#[cfg(target_os = "linux")]
pub use linux::AppAudio;
#[cfg(not(any(target_os = "linux", windows)))]
pub use unsupported::AppAudio;
#[cfg(windows)]
pub use wasapi::AppAudio;

#[cfg(any(target_os = "linux", windows))]
use mixer::Mixer;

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
    /// Every application but this one, also those that start playing later.
    All,
    Apps(Vec<String>),
}

impl Selection {
    pub fn includes(&self, key: &str) -> bool {
        match self {
            Self::All => true,
            Self::Apps(keys) => keys.iter().any(|wanted| wanted == key),
        }
    }
}

pub type AppsCallback = Box<dyn Fn(Vec<App>) + Send>;

/// Gets every mixed frame: `FRAME_SAMPLES` interleaved stereo samples at 48 kHz.
pub type FrameCallback = Box<dyn FnMut(&[i16]) + Send>;
