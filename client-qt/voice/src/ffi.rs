// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

use std::ffi::{CStr, CString, c_char, c_int, c_void};
use std::ptr;

use crate::app_audio::{App, Selection};
use crate::engine::{Engine, Quality, ScreenAudioOptions};
use crate::event::{AudioDevice, AudioKind, ErrorCode, Event, Source, TrackInfo};
use crate::microphone_check::CheckMode;
use crate::processing::Suppression;
use crate::video::{CameraOptions, FrameInput, I420View, PixelFormat, ReceivedFrame, ScreenOptions, VideoCallback, VideoSink};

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
const EVENT_TRACK_MUTED: c_int = 13;
const EVENT_TRACK_RESIZED: c_int = 14;
const EVENT_SHAREABLE_APPS: c_int = 15;
const EVENT_MICROPHONE_LEVEL: c_int = 16;

const MAX_SCREEN_VOLUME: f32 = 2.0;
const MAX_MEMBER_VOLUME: f32 = 2.0;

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
    muted: bool,
    width: u32,
    height: u32,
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
    source: c_int,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct BvApp {
    key: *const c_char,
    name: *const c_char,
    icon: *const c_char,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct MicrophoneLevelData {
    level_db: f32,
    open: bool,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct ShareableAppsData {
    apps: *const BvApp,
    count: usize,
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
    shareable_apps: ShareableAppsData,
    microphone_level: MicrophoneLevelData,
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
        Event::TrackPublished(track) => send_track(&send, EVENT_TRACK_PUBLISHED, track),
        Event::TrackUnpublished(track) => send_track(&send, EVENT_TRACK_UNPUBLISHED, track),
        Event::TrackMuted(track) => send_track(&send, EVENT_TRACK_MUTED, track),
        Event::TrackResized(track) => send_track(&send, EVENT_TRACK_RESIZED, track),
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
        Event::Error { request, code, message, source } => {
            let message = text(message);
            let data =
                ErrorData { request: *request, code: code.to_c(), message: message.as_ptr(), source: source.to_c() };
            send(EVENT_ERROR, EventData { error: data });
        }
        Event::ShareableApps { apps } => {
            let texts: Vec<[CString; 3]> = apps.iter().map(|app: &App| [text(&app.key), text(&app.name), text(&app.icon)]).collect();
            let entries: Vec<BvApp> = texts
                .iter()
                .map(|[key, name, icon]| BvApp { key: key.as_ptr(), name: name.as_ptr(), icon: icon.as_ptr() })
                .collect();

            let data = ShareableAppsData { apps: entries.as_ptr(), count: entries.len() };
            send(EVENT_SHAREABLE_APPS, EventData { shareable_apps: data });
        }
        Event::MicrophoneLevel { level, open } => {
            let data = MicrophoneLevelData { level_db: *level, open: *open };
            send(EVENT_MICROPHONE_LEVEL, EventData { microphone_level: data });
        }
    }
}

fn send_participant(send: &impl Fn(c_int, EventData), kind: c_int, identity: &str) {
    let identity = text(identity);
    let data = ParticipantData { identity: identity.as_ptr() };
    send(kind, EventData { participant: data });
}

fn send_track(send: &impl Fn(c_int, EventData), kind: c_int, track: &TrackInfo) {
    let identity = text(&track.identity);

    let data = TrackData {
        identity: identity.as_ptr(),
        source: track.source.to_c(),
        muted: track.muted,
        width: track.width,
        height: track.height,
    };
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
pub extern "C" fn bv_engine_new(
    callback: Option<EventCallback>,
    video: Option<VideoCallback>,
    user: *mut c_void,
) -> *mut BvEngine {
    let Some(function) = callback else { return ptr::null_mut() };
    let callback = Callback { function, user };

    crate::logging::install();

    match Engine::new(move |event| deliver(&callback, event), VideoSink::new(video, user)) {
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
pub extern "C" fn bv_set_noise_suppression(engine_ptr: *mut BvEngine, suppression: c_int) {
    let Some(engine) = engine(engine_ptr) else { return };

    match Suppression::from_c(suppression) {
        Some(suppression) => engine.set_noise_suppression(suppression),
        None => report_invalid(engine, 0, "noise suppression"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_input_sensitivity(engine_ptr: *mut BvEngine, automatic: bool, threshold_db: f32) {
    if let Some(engine) = engine(engine_ptr) {
        engine.set_input_sensitivity(automatic, threshold_db);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_microphone_check(engine_ptr: *mut BvEngine, mode: c_int, request: u64) {
    let Some(engine) = engine(engine_ptr) else { return };

    match CheckMode::from_c(mode) {
        Some(mode) => engine.set_microphone_check(mode, request),
        None => report_invalid(engine, request, "microphone check"),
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

#[repr(C)]
pub struct BvCameraOptions {
    width: u32,
    height: u32,
    fps: u32,
}

#[repr(C)]
pub struct BvScreenOptions {
    max_height: u32,
    fps: u32,
    kbps: u32,
    motion: bool,
}

#[repr(C)]
pub struct BvFrameInput {
    format: c_int,
    width: u32,
    height: u32,
    planes: [*const u8; 3],
    strides: [i32; 3],
    rotation: i32,
    timestamp_us: i64,
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_camera(engine_ptr: *mut BvEngine, enabled: bool, options: *const BvCameraOptions) {
    let Some(engine) = engine(engine_ptr) else { return };

    if !enabled {
        engine.set_camera(None);
        return;
    }

    // SAFETY: the caller passes NULL or a valid options struct, read only during the call.
    let wanted = match unsafe { options.as_ref() } {
        Some(options) => CameraOptions::from_c(options.width, options.height, options.fps),
        None => Some(CameraOptions::default()),
    };

    match wanted {
        Some(options) => engine.set_camera(Some(options)),
        None => report_invalid(engine, 0, "camera options"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_screen(engine_ptr: *mut BvEngine, enabled: bool, options: *const BvScreenOptions) {
    let Some(engine) = engine(engine_ptr) else { return };

    if !enabled {
        engine.set_screen(None);
        return;
    }

    // SAFETY: the caller passes NULL or a valid options struct, read only during the call.
    let wanted = match unsafe { options.as_ref() } {
        Some(options) => ScreenOptions::from_c(options.max_height, options.fps, options.kbps, options.motion),
        None => ScreenOptions::from_c(0, 0, 0, false),
    };

    match wanted {
        Some(options) => engine.set_screen(Some(options)),
        None => report_invalid(engine, 0, "screen options"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_push_camera_frame(engine_ptr: *mut BvEngine, frame: *const BvFrameInput) -> bool {
    push_frame(engine_ptr, Source::Camera, frame)
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_push_screen_frame(engine_ptr: *mut BvEngine, frame: *const BvFrameInput) -> bool {
    push_frame(engine_ptr, Source::Screen, frame)
}

fn push_frame(engine_ptr: *mut BvEngine, source: Source, frame: *const BvFrameInput) -> bool {
    let Some(engine) = engine(engine_ptr) else { return false };

    // SAFETY: the caller passes NULL or a valid frame, read only during the call.
    let Some(frame) = (unsafe { frame.as_ref() }) else { return false };
    let Some(format) = PixelFormat::from_c(frame.format) else { return false };

    engine.push_frame(source, &FrameInput {
        format,
        width: frame.width,
        height: frame.height,
        planes: frame.planes,
        strides: frame.strides,
        rotation: frame.rotation,
        timestamp_us: frame.timestamp_us,
    })
}

#[repr(C)]
pub struct BvScreenAudioOptions {
    all: bool,
    apps: *const *const c_char,
    count: usize,
    kbps: u32,
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_watch_shareable_apps(engine_ptr: *mut BvEngine, watching: bool) {
    if let Some(engine) = engine(engine_ptr) {
        engine.watch_shareable_apps(watching);
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_screen_audio(engine_ptr: *mut BvEngine, enabled: bool, options: *const BvScreenAudioOptions) {
    let Some(engine) = engine(engine_ptr) else { return };

    // SAFETY: the caller passes NULL or a valid options struct, read only during the call.
    let options = match (enabled, unsafe { options.as_ref() }) {
        (false, _) => {
            engine.set_screen_audio(None);
            return;
        }
        (true, None) => None,
        (true, Some(options)) => screen_audio_options(options),
    };

    match options {
        Some(options) => engine.set_screen_audio(Some(options)),
        None => report_invalid(engine, 0, "screen audio options"),
    }
}

fn screen_audio_options(options: &BvScreenAudioOptions) -> Option<ScreenAudioOptions> {
    let selection = if options.all {
        Selection::All
    } else if options.count == 0 {
        Selection::Apps(Vec::new())
    } else if options.apps.is_null() {
        return None;
    } else {
        // SAFETY: the caller passes `count` valid strings, read only during the call.
        let keys = unsafe { std::slice::from_raw_parts(options.apps, options.count) };
        Selection::Apps(keys.iter().map(|key| string(*key)).collect::<Option<Vec<_>>>()?)
    };

    ScreenAudioOptions::new(selection, options.kbps)
}

fn video_source(value: c_int) -> Option<Source> {
    Source::from_c(value).filter(|source| matches!(source, Source::Camera | Source::Screen))
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_watch_video(engine_ptr: *mut BvEngine, identity: *const c_char, source: c_int, quality: c_int) {
    let Some(engine) = engine(engine_ptr) else { return };

    match (string(identity), video_source(source), Quality::from_c(quality)) {
        (Some(identity), Some(source), Some(quality)) => engine.watch_video(identity, source, quality),
        _ => report_invalid(engine, 0, "video track or quality"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_unwatch_video(engine_ptr: *mut BvEngine, identity: *const c_char, source: c_int) {
    let Some(engine) = engine(engine_ptr) else { return };

    match (string(identity), video_source(source)) {
        (Some(identity), Some(source)) => engine.unwatch_video(identity, source),
        _ => report_invalid(engine, 0, "video track"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_screen_volume(engine_ptr: *mut BvEngine, identity: *const c_char, volume: f32) {
    let Some(engine) = engine(engine_ptr) else { return };

    match string(identity) {
        Some(identity) if (0.0..=MAX_SCREEN_VOLUME).contains(&volume) => engine.set_screen_volume(identity, f64::from(volume)),
        _ => report_invalid(engine, 0, "screen volume"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_set_member_volume(engine_ptr: *mut BvEngine, identity: *const c_char, volume: f32) {
    let Some(engine) = engine(engine_ptr) else { return };

    match string(identity) {
        Some(identity) if (0.0..=MAX_MEMBER_VOLUME).contains(&volume) => engine.set_member_volume(identity, f64::from(volume)),
        _ => report_invalid(engine, 0, "member volume"),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_video_frame_i420(frame: *const ReceivedFrame) -> I420View {
    // SAFETY: the caller passes a frame it owns that has not been freed.
    match unsafe { frame.as_ref() } {
        Some(frame) => frame.view(),
        None => ReceivedFrame::empty_view(),
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn bv_video_frame_free(frame: *mut ReceivedFrame) {
    if !frame.is_null() {
        // SAFETY: the pointer came from the video callback and is freed once.
        drop(unsafe { Box::from_raw(frame) });
    }
}
