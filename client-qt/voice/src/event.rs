// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

use std::ffi::c_int;
use std::sync::mpsc::{self, RecvTimeoutError, Sender};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::thread::{self, JoinHandle};
use std::time::Duration;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AudioKind {
    Input,
    Output,
}

impl AudioKind {
    pub fn from_c(value: c_int) -> Option<Self> {
        match value {
            0 => Some(Self::Input),
            1 => Some(Self::Output),
            _ => None,
        }
    }

    pub fn to_c(self) -> c_int {
        match self {
            Self::Input => 0,
            Self::Output => 1,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Source {
    Unknown,
    Microphone,
    Camera,
    Screen,
    ScreenAudio,
}

impl Source {
    pub fn to_c(self) -> c_int {
        match self {
            Self::Unknown => 0,
            Self::Microphone => 1,
            Self::Camera => 2,
            Self::Screen => 3,
            Self::ScreenAudio => 4,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ErrorCode {
    ConnectFailed,
    PublishFailed,
    AudioUnavailable,
    DeviceNotFound,
    DeviceFailed,
    InvalidArgument,
}

impl ErrorCode {
    pub fn to_c(self) -> c_int {
        match self {
            Self::ConnectFailed => 1,
            Self::PublishFailed => 2,
            Self::AudioUnavailable => 3,
            Self::DeviceNotFound => 4,
            Self::DeviceFailed => 5,
            Self::InvalidArgument => 6,
        }
    }
}

pub struct AudioDevice {
    pub name: String,
    pub index: usize,
}

pub enum Event {
    Connected,
    Disconnected { reason: String },
    Reconnecting,
    Reconnected,
    ParticipantJoined { identity: String },
    ParticipantLeft { identity: String },
    TrackPublished { identity: String, source: Source },
    TrackUnpublished { identity: String, source: Source },
    ActiveSpeakers { identities: Vec<String> },
    LocalAudioLevel { level: f32 },
    /// `request` is the device command this answers, 0 for none.
    AudioDevices { request: u64, kind: AudioKind, devices: Vec<AudioDevice>, current: Option<usize> },
    Error { request: u64, code: ErrorCode, message: String },
}

#[derive(Clone)]
pub struct Emitter {
    sender: Sender<Event>,
}

impl Emitter {
    pub fn emit(&self, event: Event) {
        let _ = self.sender.send(event);
    }

    pub fn error(&self, code: ErrorCode, message: impl Into<String>) {
        self.answer_error(0, code, message);
    }

    /// An error answering the device command `request`.
    pub fn answer_error(&self, request: u64, code: ErrorCode, message: impl Into<String>) {
        self.emit(Event::Error { request, code, message: message.into() });
    }
}

pub struct Dispatcher {
    closed: Arc<AtomicBool>,
    thread: JoinHandle<()>,
}

impl Dispatcher {
    /// Events reach `deliver` one at a time, in order, from a single thread that holds no locks.
    pub fn start(deliver: impl Fn(&Event) + Send + 'static) -> (Emitter, Dispatcher) {
        let (sender, receiver) = mpsc::channel();
        let closed = Arc::new(AtomicBool::new(false));
        let thread_closed = closed.clone();

        let thread = thread::Builder::new()
            .name("bv-events".into())
            .spawn(move || {
                loop {
                    match receiver.recv_timeout(Duration::from_millis(50)) {
                        Ok(event) if !thread_closed.load(Ordering::Acquire) => deliver(&event),
                        Ok(_) => {}
                        Err(RecvTimeoutError::Timeout) if thread_closed.load(Ordering::Acquire) => break,
                        Err(RecvTimeoutError::Timeout) => {}
                        Err(RecvTimeoutError::Disconnected) => break,
                    }
                }
            })
            .expect("spawn event thread");

        (Emitter { sender }, Dispatcher { closed, thread })
    }

    /// Drops what is still queued and returns once no callback can run any more.
    pub fn stop(self) {
        self.closed.store(true, Ordering::Release);
        let _ = self.thread.join();
    }
}
