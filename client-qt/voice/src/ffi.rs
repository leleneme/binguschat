// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

use std::ffi::{CStr, CString, c_char, c_int, c_void};
use std::ptr;

use crate::engine::Engine;
use crate::event::{AudioDevice, AudioKind, ErrorCode, Event};

pub struct BvEngine(Engine);

const EVENT_CONNECTED: c_int = 1;
const EVENT_DISCONNECTED: c_int = 2;
const EVENT_RECONNECTING: c_int = 3;
const EVENT_RECONNECTED: c_int = 4;
const EVENT_PARTICIPANT_JOINED: c_int = 5;
const EVENT_PARTICIPANT_LEFT: c_int = 6;
const EVENT_TRACK_PUBLISHED: c_int = 7;
const EVENT_TRACK_UNPUBLISHED: c_int = 8;
const EVENT_ACTIVE_SPEAKERS: c_int = 9;
const EVENT_LOCAL_AUDIO_LEVEL: c_int = 10;
const EVENT_AUDIO_DEVICES: c_int = 11;
const EVENT_ERROR: c_int = 12;

#[repr(C)]
#[derive(Clone, Copy)]
struct DisconnectedData {
    reason: *const c_char,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct ParticipantData {
    identity: *const c_char,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct TrackData {
    identity: *const c_char,
    source: c_int,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct ActiveSpeakersData {
    identities: *const *const c_char,
    count: usize,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct LocalAudioLevelData {
    level: f32,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct BvAudioDevice {
    name: *const c_char,
    index: i32,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct AudioDevicesData {
    request: u64,
    kind: c_int,
    devices: *const BvAudioDevice,
    count: usize,
    current: i32,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct ErrorData {
    request: u64,
    code: c_int,
    message: *const c_char,
}

#[repr(C)]
union EventData {
    none: (),
    disconnected: DisconnectedData,
    participant: ParticipantData,
    track: TrackData,
    active_speakers: ActiveSpeakersData,
    local_audio_level: LocalAudioLevelData,
    audio_devices: AudioDevicesData,
    error: ErrorData,
}

#[repr(C)]
pub struct BvEvent {
    kind: c_int,
    data: EventData,
}

type EventCallback = extern "C" fn(user: *mut c_void, event: *const BvEvent);

struct Callback {
    function: EventCallback,
    user: *mut c_void,
}

// The caller guarantees `user` may be used from any thread, as documented in the header.
unsafe impl Send for Callback {}

fn text(value: &str) -> CString {
    CString::new(value.replace('\0', "")).unwrap_or_default()
}

fn index_of(index: usize) -> i32 {
    i32::try_from(index).unwrap_or(i32::MAX)
}

fn deliver(callback: &Callback, event: &Event) {
    let send = |kind: c_int, data: EventData| {
        let event = BvEvent { kind, data };
        (callback.function)(callback.user, &event);
    };

    match event {
        Event::Connected => send(EVENT_CONNECTED, EventData { none: () }),
        Event::Reconnecting => send(EVENT_RECONNECTING, EventData { none: () }),
        Event::Reconnected => send(EVENT_RECONNECTED, EventData { none: () }),
        Event::Disconnected { reason } => {
            let reason = text(reason);
            let data = DisconnectedData { reason: reason.as_ptr() };
            send(EVENT_DISCONNECTED, EventData { disconnected: data });
        }
        Event::ParticipantJoined { identity } => send_participant(&send, EVENT_PARTICIPANT_JOINED, identity),
        Event::ParticipantLeft { identity } => send_participant(&send, EVENT_PARTICIPANT_LEFT, identity),
        Event::TrackPublished { identity, source } => {
            send_track(&send, EVENT_TRACK_PUBLISHED, identity, source.to_c());
        }
        Event::TrackUnpublished { identity, source } => {
            send_track(&send, EVENT_TRACK_UNPUBLISHED, identity, source.to_c());
        }
        Event::ActiveSpeakers { identities } => {
            let owned: Vec<CString> = identities.iter().map(|identity| text(identity)).collect();
            let pointers: Vec<*const c_char> = owned.iter().map(|identity| identity.as_ptr()).collect();

            let data = ActiveSpeakersData { identities: pointers.as_ptr(), count: pointers.len() };
            send(EVENT_ACTIVE_SPEAKERS, EventData { active_speakers: data });
        }
        Event::LocalAudioLevel { level } => {
            let data = LocalAudioLevelData { level: *level };
            send(EVENT_LOCAL_AUDIO_LEVEL, EventData { local_audio_level: data });
        }
        Event::AudioDevices { request, kind, devices, current } => {
            let names: Vec<CString> = devices.iter().map(|device: &AudioDevice| text(&device.name)).collect();
            let entries: Vec<BvAudioDevice> = devices
                .iter()
                .zip(&names)
                .map(|(device, name)| BvAudioDevice { name: name.as_ptr(), index: index_of(device.index) })
                .collect();

            let data = AudioDevicesData {
                request: *request,
                kind: kind.to_c(),
                devices: entries.as_ptr(),
                count: entries.len(),
                current: current.map_or(-1, index_of),
            };
            send(EVENT_AUDIO_DEVICES, EventData { audio_devices: data });
        }
        Event::Error { request, code, message } => {
            let message = text(message);
            let data = ErrorData { request: *request, code: code.to_c(), message: message.as_ptr() };
            send(EVENT_ERROR, EventData { error: data });
        }
    }
}

fn send_participant(send: &impl Fn(c_int, EventData), kind: c_int, identity: &str) {
    let identity = text(identity);
    let data = ParticipantData { identity: identity.as_ptr() };
    send(kind, EventData { participant: data });
}

fn send_track(send: &impl Fn(c_int, EventData), kind: c_int, identity: &str, source: c_int) {
    let identity = text(identity);
    let data = TrackData { identity: identity.as_ptr(), source };
    send(kind, EventData { track: data });
}

fn engine<'a>(engine: *mut BvEngine) -> Option<&'a Engine> {
    // SAFETY: the caller passes a pointer from bv_engine_new that has not been freed.
    unsafe { engine.as_ref() }.map(|engine| &engine.0)
}

fn string(value: *const c_char) -> Option<String> {
    if value.is_null() {
        return None;
    }

    // SAFETY: the caller passes a NUL-terminated string.
    let value = unsafe { CStr::from_ptr(value) };
    value.to_str().ok().map(str::to_owned)
}

fn report_invalid(engine: &Engine, request: u64, what: &str) {
    engine.report(request, ErrorCode::InvalidArgument, format!("invalid {what}"));
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_engine_new(callback: Option<EventCallback>, user: *mut c_void) -> *mut BvEngine {
    let Some(function) = callback else { return ptr::null_mut() };
    let callback = Callback { function, user };

    match Engine::new(move |event| deliver(&callback, event)) {
        Some(engine) => Box::into_raw(Box::new(BvEngine(engine))),
        None => ptr::null_mut(),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_engine_free(engine: *mut BvEngine) {
    if engine.is_null() {
        return;
    }

    // SAFETY: the pointer came from bv_engine_new and is freed once.
    let engine = unsafe { Box::from_raw(engine) };
    engine.0.shutdown();
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_connect(engine_ptr: *mut BvEngine, url: *const c_char, token: *const c_char) {
    let Some(engine) = engine(engine_ptr) else { return };

    match (string(url), string(token)) {
        (Some(url), Some(token)) => engine.connect(url, token),
        _ => report_invalid(engine, 0, "url or token"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_disconnect(engine_ptr: *mut BvEngine) {
    if let Some(engine) = engine(engine_ptr) {
        engine.disconnect();
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_microphone_muted(engine_ptr: *mut BvEngine, muted: bool) {
    if let Some(engine) = engine(engine_ptr) {
        engine.set_microphone_muted(muted);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_deafened(engine_ptr: *mut BvEngine, deafened: bool) {
    if let Some(engine) = engine(engine_ptr) {
        engine.set_deafened(deafened);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_audio_devices(engine_ptr: *mut BvEngine, kind: c_int, request: u64) {
    let Some(engine) = engine(engine_ptr) else { return };

    match AudioKind::from_c(kind) {
        Some(kind) => engine.list_audio_devices(kind, request),
        None => report_invalid(engine, request, "audio device kind"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_select_audio_device(
    engine_ptr: *mut BvEngine,
    kind: c_int,
    name: *const c_char,
    request: u64,
) {
    let Some(engine) = engine(engine_ptr) else { return };

    match (AudioKind::from_c(kind), string(name)) {
        (Some(kind), Some(name)) => engine.select_audio_device(kind, name, request),
        _ => report_invalid(engine, request, "audio device kind or name"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_echo_cancellation(engine_ptr: *mut BvEngine, enabled: bool) {
    if let Some(engine) = engine(engine_ptr) {
        engine.set_processing(|processing| processing.echo_cancellation = enabled);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_noise_suppression(engine_ptr: *mut BvEngine, enabled: bool) {
    if let Some(engine) = engine(engine_ptr) {
        engine.set_processing(|processing| processing.noise_suppression = enabled);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_auto_gain_control(engine_ptr: *mut BvEngine, enabled: bool) {
    if let Some(engine) = engine(engine_ptr) {
        engine.set_processing(|processing| processing.auto_gain_control = enabled);
    }
}
