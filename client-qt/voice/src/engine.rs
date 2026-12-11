// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

use std::borrow::Cow;
use std::sync::mpsc::{self, Sender};
use std::collections::HashMap;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError, RwLock};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use futures_util::FutureExt;
use livekit::PlatformAudio;
use livekit::webrtc::audio_frame::AudioFrame;
use livekit::webrtc::audio_source::native::NativeAudioSource;
use tokio::runtime::{Builder, Runtime};

use crate::app_audio::{self, AppAudio, Selection};
use crate::audio::{self, AudioCommand};
use crate::event::{AudioKind, Dispatcher, Emitter, ErrorCode, Event, Source};
use crate::microphone_check::{self, CheckMode, RunningCheck};
use crate::processing::{self, Suppression};
use crate::session::{self, Session};
use crate::video::{CameraOptions, FrameInput, LocalVideo, ScreenOptions, VideoSink};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Quality {
    Low,
    Medium,
    High,
}

impl Quality {
    pub fn from_c(value: i32) -> Option<Self> {
        match value {
            0 => Some(Self::Low),
            1 => Some(Self::Medium),
            2 => Some(Self::High),
            _ => None,
        }
    }
}

pub type WatchKey = (String, Source);

pub const DEFAULT_SCREEN_AUDIO_KBPS: u32 = 128;
const MAX_SCREEN_AUDIO_KBPS: u32 = 510;

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ScreenAudioOptions {
    pub selection: Selection,
    pub kbps: u32,
}

impl ScreenAudioOptions {
    /// 0 kbps means the default.
    pub fn new(selection: Selection, kbps: u32) -> Option<Self> {
        let kbps = if kbps == 0 { DEFAULT_SCREEN_AUDIO_KBPS } else { kbps };
        (6..=MAX_SCREEN_AUDIO_KBPS).contains(&kbps).then_some(Self { selection, kbps })
    }
}

pub type AudioInput = Arc<RwLock<Option<NativeAudioSource>>>;

pub struct Shared {
    pub emitter: Emitter,
    pub video: VideoSink,
    camera_input: RwLock<Option<Arc<LocalVideo>>>,
    screen_input: RwLock<Option<Arc<LocalVideo>>>,
    screen_audio_input: AudioInput,
    state: Mutex<State>,
    audio_creation: Mutex<()>,
}

impl Shared {
    pub fn state(&self) -> MutexGuard<'_, State> {
        self.state.lock().unwrap_or_else(PoisonError::into_inner)
    }

    /// Held while the audio is being created, which can take a while: the state stays usable meanwhile.
    fn input_slot(&self, source: Source) -> &RwLock<Option<Arc<LocalVideo>>> {
        if source == Source::Screen { &self.screen_input } else { &self.camera_input }
    }

    pub fn video_input(&self, source: Source) -> Option<Arc<LocalVideo>> {
        self.input_slot(source).read().unwrap_or_else(PoisonError::into_inner).clone()
    }

    pub fn set_video_input(&self, source: Source, input: Option<Arc<LocalVideo>>) {
        *self.input_slot(source).write().unwrap_or_else(PoisonError::into_inner) = input;
    }

    pub fn set_screen_audio_input(&self, source: Option<NativeAudioSource>) {
        *self.screen_audio_input.write().unwrap_or_else(PoisonError::into_inner) = source;
    }

    pub fn creating_audio(&self) -> MutexGuard<'_, ()> {
        self.audio_creation.lock().unwrap_or_else(PoisonError::into_inner)
    }
}

#[derive(Default)]
pub struct State {
    pub audio: Option<PlatformAudio>,
    pub session: Option<Session>,
    pub generation: u64,
    pub microphone_muted: bool,
    pub deafened: bool,
    pub camera: Option<CameraOptions>,
    pub screen: Option<ScreenOptions>,
    pub screen_audio: Option<ScreenAudioOptions>,
    pub watches: HashMap<WatchKey, Quality>,
    pub screen_volumes: HashMap<String, f64>,
    pub member_volumes: HashMap<String, f64>,
    pub check: Option<RunningCheck>,
    pub check_generation: u64,
    selected_input: Option<String>,
    selected_output: Option<String>,
}

impl State {
    pub fn volumes_mut(&mut self, screen: bool) -> &mut HashMap<String, f64> {
        if screen { &mut self.screen_volumes } else { &mut self.member_volumes }
    }

    pub fn selected_device(&self, kind: AudioKind) -> Option<&str> {
        match kind {
            AudioKind::Input => self.selected_input.as_deref(),
            AudioKind::Output => self.selected_output.as_deref(),
        }
    }

    pub fn select_device(&mut self, kind: AudioKind, name: String) {
        match kind {
            AudioKind::Input => self.selected_input = Some(name),
            AudioKind::Output => self.selected_output = Some(name),
        }
    }
}

pub struct Engine {
    runtime: Runtime,
    shared: Arc<Shared>,
    audio_commands: Sender<AudioCommand>,
    audio_worker: JoinHandle<()>,
    app_audio: Mutex<Option<AppAudio>>,
    dispatcher: Dispatcher,
}

impl Engine {
    pub fn new(deliver: impl Fn(&crate::event::Event) + Send + 'static, video: VideoSink) -> Option<Engine> {
        let runtime = Builder::new_multi_thread()
            .worker_threads(2)
            .enable_all()
            .thread_name("bv-runtime")
            .build()
            .ok()?;

        let (emitter, dispatcher) = Dispatcher::start(deliver);

        let shared = Arc::new(Shared {
            emitter,
            video,
            camera_input: RwLock::new(None),
            screen_input: RwLock::new(None),
            screen_audio_input: Arc::new(RwLock::new(None)),
            state: Mutex::new(State::default()),
            audio_creation: Mutex::new(()),
        });

        let (audio_commands, audio_receiver) = mpsc::channel();
        let worker_shared = shared.clone();
        let audio_worker = thread::Builder::new()
            .name("bv-audio".into())
            .spawn(move || audio::run_worker(worker_shared, audio_receiver))
            .ok()?;

        // The audio starts with the engine, off the caller's thread; a failure is reported by what needs it.
        let _ = audio_commands.send(AudioCommand::Prepare);

        Some(Engine { runtime, shared, audio_commands, audio_worker, app_audio: Mutex::new(None), dispatcher })
    }

    pub fn report(&self, request: u64, code: ErrorCode, message: String) {
        self.shared.emitter.answer_error(request, code, message);
    }

    pub fn connect(&self, url: String, token: String) {
        session::start(self.runtime.handle(), &self.shared, url, token);
    }

    pub fn disconnect(&self) {
        session::stop(self.runtime.handle(), &self.shared);
    }

    pub fn set_microphone_muted(&self, muted: bool) {
        let _runtime = self.runtime.enter();
        session::set_microphone_muted(&self.shared, muted);
    }

    pub fn set_deafened(&self, deafened: bool) {
        session::set_deafened(&self.shared, deafened);
    }

    pub fn set_screen_volume(&self, identity: String, volume: f64) {
        session::set_screen_volume(&self.shared, identity, volume);
    }

    pub fn set_member_volume(&self, identity: String, volume: f64) {
        session::set_member_volume(&self.shared, identity, volume);
    }

    pub fn set_camera(&self, options: Option<CameraOptions>) {
        session::set_camera(self.runtime.handle(), &self.shared, options);
    }

    pub fn set_screen(&self, options: Option<ScreenOptions>) {
        session::set_screen(self.runtime.handle(), &self.shared, options);
    }

    pub fn push_frame(&self, source: Source, frame: &FrameInput) -> bool {
        match self.shared.video_input(source) {
            Some(input) => input.push(frame),
            None => false,
        }
    }

    /// While watching, the applications playing sound are sent at once and on every change; an empty
    /// list when they cannot be known.
    pub fn watch_shareable_apps(&self, watching: bool) {
        let mut app_audio = self.app_audio.lock().unwrap_or_else(PoisonError::into_inner);

        if !watching {
            if let Some(app_audio) = app_audio.as_ref() {
                app_audio.watch(false);
            }

            return;
        }

        match start_app_audio(&self.shared, &mut app_audio) {
            Ok(app_audio) => app_audio.watch(true),
            Err(_) => self.shared.emitter.emit(Event::ShareableApps { apps: Vec::new() }),
        }
    }

    pub fn set_screen_audio(&self, options: Option<ScreenAudioOptions>) {
        let mut app_audio = self.app_audio.lock().unwrap_or_else(PoisonError::into_inner);

        match &options {
            Some(options) => match start_app_audio(&self.shared, &mut app_audio) {
                Ok(app_audio) => app_audio.capture(Some(options.selection.clone())),
                Err(message) => {
                    drop(app_audio);
                    self.shared.emitter.track_error(ErrorCode::DeviceFailed, Source::ScreenAudio, message);
                    session::set_screen_audio(self.runtime.handle(), &self.shared, None);
                    return;
                }
            },
            None => {
                if let Some(app_audio) = app_audio.as_ref() {
                    app_audio.capture(None);
                }
            }
        }

        drop(app_audio);
        session::set_screen_audio(self.runtime.handle(), &self.shared, options);
    }

    pub fn watch_video(&self, identity: String, source: Source, quality: Quality) {
        session::watch(self.runtime.handle(), &self.shared, (identity, source), Some(quality));
    }

    pub fn unwatch_video(&self, identity: String, source: Source) {
        session::watch(self.runtime.handle(), &self.shared, (identity, source), None);
    }

    pub fn list_audio_devices(&self, kind: AudioKind, request: u64) {
        let _ = self.audio_commands.send(AudioCommand::ListDevices(kind, request));
    }

    pub fn select_audio_device(&self, kind: AudioKind, name: String, request: u64) {
        let _ = self.audio_commands.send(AudioCommand::SelectDevice(kind, name, request));
    }

    pub fn set_noise_suppression(&self, suppression: Suppression) {
        processing::set_suppression(suppression);
    }

    pub fn set_input_sensitivity(&self, automatic: bool, threshold_db: f32) {
        processing::set_gate(automatic, threshold_db);
    }

    pub fn set_microphone_check(&self, mode: CheckMode, request: u64) {
        microphone_check::set(self.runtime.handle(), &self.shared, mode, request);
    }

    /// Leaves the room and stops every thread; no callback runs after it returns.
    pub fn shutdown(self) {
        self.dispatcher.stop();
        let check = self.shared.state().check.take();
        drop(check);
        drop(self.app_audio.lock().unwrap_or_else(PoisonError::into_inner).take());
        self.shared.video.close();

        let session = self.shared.state().session.take();
        if let Some(room) = session.and_then(Session::into_room) {
            let _ = self.runtime.block_on(async {
                tokio::time::timeout(Duration::from_secs(2), room.close()).await
            });
        }

        drop(self.audio_commands);
        let stopped = join_within(self.audio_worker, Duration::from_secs(2));

        self.runtime.shutdown_timeout(Duration::from_secs(2));

        // A worker still running is stuck in webrtc, where releasing the audio would wait on it too: leave both.
        let audio = self.shared.state().audio.take();
        if !stopped {
            std::mem::forget(audio);
        }
    }
}

/// Started on first use; mixed frames go to the screen audio track.
fn start_app_audio<'a>(shared: &Shared, slot: &'a mut Option<AppAudio>) -> Result<&'a AppAudio, String> {
    if slot.is_none() {
        let emitter = shared.emitter.clone();
        let input = shared.screen_audio_input.clone();

        let apps = Box::new(move |apps| emitter.emit(Event::ShareableApps { apps }));

        let frames = Box::new(move |samples: &[i16]| {
            let source = input.read().unwrap_or_else(PoisonError::into_inner);

            if let Some(source) = source.as_ref() {
                let frame = AudioFrame {
                    data: Cow::Borrowed(samples),
                    sample_rate: app_audio::RATE,
                    num_channels: app_audio::CHANNELS,
                    samples_per_channel: (samples.len() / app_audio::CHANNELS as usize) as u32,
                };

                // Without a queue the source takes the frame during the call.
                let _ = source.capture_frame(&frame).now_or_never();
            }
        });

        *slot = Some(AppAudio::start(apps, frames)?);
    }

    Ok(slot.as_ref().expect("started above"))
}

/// False when the thread is still running after the timeout; it is left behind.
fn join_within(thread: JoinHandle<()>, timeout: Duration) -> bool {
    let deadline = Instant::now() + timeout;

    while !thread.is_finished() {
        if Instant::now() >= deadline {
            return false;
        }

        thread::sleep(Duration::from_millis(10));
    }

    let _ = thread.join();
    true
}
