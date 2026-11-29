// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

use std::sync::mpsc::Receiver;
use std::sync::Arc;

use livekit::{AudioProcessingOptions, PlatformAudio};

use crate::engine::Shared;
use crate::event::{AudioDevice, AudioKind, ErrorCode, Event};

#[derive(Clone, Copy)]
pub struct Processing {
    pub echo_cancellation: bool,
    pub noise_suppression: bool,
    pub auto_gain_control: bool,
}

impl Default for Processing {
    fn default() -> Self {
        Self { echo_cancellation: true, noise_suppression: true, auto_gain_control: true }
    }
}

/// Device commands carry the caller's request, which their answer repeats.
pub enum AudioCommand {
    ListDevices(AudioKind, u64),
    SelectDevice(AudioKind, String, u64),
    ApplyProcessing,
}

/// Runs device and processing commands one at a time, off the caller's thread.
pub fn run_worker(shared: Arc<Shared>, commands: Receiver<AudioCommand>) {
    for command in commands {
        match command {
            AudioCommand::ListDevices(kind, request) => report_devices(&shared, kind, request),
            AudioCommand::SelectDevice(kind, name, request) => select_device(&shared, kind, &name, request),
            AudioCommand::ApplyProcessing => apply_processing(&shared),
        }
    }
}

/// The engine's single `PlatformAudio`, created on first use if it could not be at startup. A failure
/// answers `request`.
pub fn ensure_audio(shared: &Shared, request: u64) -> Option<PlatformAudio> {
    let (existing, processing) = {
        let state = shared.state();
        (state.audio.clone(), state.processing)
    };

    if existing.is_some() {
        return existing;
    }

    match create_audio(processing) {
        Ok(audio) => Some(shared.state().audio.get_or_insert(audio).clone()),
        Err(message) => {
            shared.emitter.answer_error(request, ErrorCode::AudioUnavailable, message);
            None
        }
    }
}

pub fn create_audio(processing: Processing) -> Result<PlatformAudio, String> {
    let audio = PlatformAudio::new().map_err(|error| format!("audio devices: {error}"))?;

    if let Err(error) = configure(&audio, processing) {
        return Err(format!("audio processing: {error}"));
    }

    Ok(audio)
}

fn configure(audio: &PlatformAudio, processing: Processing) -> Result<(), livekit::AudioError> {
    audio.configure_audio_processing(AudioProcessingOptions {
        echo_cancellation: processing.echo_cancellation,
        noise_suppression: processing.noise_suppression,
        auto_gain_control: processing.auto_gain_control,
        ..Default::default()
    })
}

fn apply_processing(shared: &Shared) {
    let Some(audio) = ensure_audio(shared, 0) else { return };
    let processing = shared.state().processing;

    if let Err(error) = configure(&audio, processing) {
        shared.emitter.error(ErrorCode::DeviceFailed, format!("audio processing: {error}"));
    }
}

fn devices(audio: &PlatformAudio, kind: AudioKind) -> Vec<AudioDevice> {
    match kind {
        AudioKind::Input => audio
            .recording_devices()
            .map(|device| AudioDevice { name: device.name, index: device.index })
            .collect(),
        AudioKind::Output => audio
            .playout_devices()
            .map(|device| AudioDevice { name: device.name, index: device.index })
            .collect(),
    }
}

fn report_devices(shared: &Shared, kind: AudioKind, request: u64) {
    let Some(audio) = ensure_audio(shared, request) else { return };
    let list = devices(&audio, kind);

    let selected = shared.state().selected_device(kind).map(str::to_owned);
    let current = match selected {
        Some(name) => list.iter().find(|device| device.name == name).map(|device| device.index),
        None => list.first().map(|device| device.index),
    };

    shared.emitter.emit(Event::AudioDevices { request, kind, devices: list, current });
}

fn select_device(shared: &Shared, kind: AudioKind, name: &str, request: u64) {
    let Some(audio) = ensure_audio(shared, request) else { return };

    let Some(device) = devices(&audio, kind).into_iter().find(|device| device.name == name) else {
        let message = format!("no audio device named {name:?}");
        shared.emitter.answer_error(request, ErrorCode::DeviceNotFound, message);
        return;
    };

    let result = match kind {
        AudioKind::Input => audio.switch_recording_device_by_index(device.index),
        AudioKind::Output => audio.switch_playout_device_by_index(device.index),
    };

    match result {
        Ok(()) => {
            shared.state().select_device(kind, name.to_owned());
            report_devices(shared, kind, request);
        }
        Err(error) => {
            let message = format!("switching to {name:?}: {error}");
            shared.emitter.answer_error(request, ErrorCode::DeviceFailed, message);
        }
    }
}
