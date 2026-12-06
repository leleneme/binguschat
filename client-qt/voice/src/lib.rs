// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#[cfg(target_os = "linux")]
mod app_audio;
#[cfg(not(target_os = "linux"))]
#[path = "app_audio_stub.rs"]
mod app_audio;
mod audio;
mod engine;
mod event;
mod ffi;
mod microphone_check;
mod processing;
mod session;
mod video;
