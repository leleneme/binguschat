// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

//! What other applications play, through WASAPI's process loopback (Windows 10 version 2004 and
//! later). The list comes from the audio sessions of every output device.

use std::collections::{HashMap, HashSet};
use std::mem::ManuallyDrop;
use std::path::Path;
use std::sync::mpsc::{self, TryRecvError};
use std::sync::Arc;
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use windows::Win32::Foundation::{CloseHandle, E_FAIL, E_NOINTERFACE, HANDLE};
use windows::Win32::Media::Audio::{
    eRender, ActivateAudioInterfaceAsync, AudioSessionStateActive, AudioSessionStateExpired, IActivateAudioInterfaceAsyncOperation,
    IActivateAudioInterfaceCompletionHandler, IActivateAudioInterfaceCompletionHandler_Impl, IAudioCaptureClient, IAudioClient,
    IAudioSessionControl2, IAudioSessionManager2, IMMDeviceEnumerator, MMDeviceEnumerator, AUDCLNT_BUFFERFLAGS_SILENT,
    AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, AUDCLNT_STREAMFLAGS_LOOPBACK,
    AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, AUDIOCLIENT_ACTIVATION_PARAMS, AUDIOCLIENT_ACTIVATION_PARAMS_0,
    AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK, AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS, DEVICE_STATE_ACTIVE, PROCESS_LOOPBACK_MODE,
    PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE, PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE,
    VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, WAVEFORMATEX,
};
use windows::Win32::Media::Multimedia::WAVE_FORMAT_IEEE_FLOAT;
use windows::Win32::Storage::FileSystem::{GetFileVersionInfoSizeW, GetFileVersionInfoW, VerQueryValueW};
use windows::Win32::System::Com::StructuredStorage::{PROPVARIANT, PROPVARIANT_0, PROPVARIANT_0_0, PROPVARIANT_0_0_0};
use windows::Win32::System::Com::{
    CoCreateInstance, CoInitializeEx, CoUninitialize, IAgileObject, IAgileObject_Impl, BLOB, CLSCTX_ALL, COINIT_MULTITHREADED,
};
use windows::Win32::System::Threading::{
    CreateEventW, OpenProcess, QueryFullProcessImageNameW, SetEvent, WaitForMultipleObjects, INFINITE, PROCESS_NAME_WIN32,
    PROCESS_QUERY_LIMITED_INFORMATION,
};
use windows::Win32::System::Variant::VT_BLOB;
use windows::core::{implement, Error, Interface, Ref, Result, HRESULT, HSTRING, IUnknown, PCWSTR, PWSTR, w};

use super::{App, AppsCallback, CHANNELS, FrameCallback, Mixer, RATE, Selection};

// How often the sessions are looked at again, while the list or a choice of applications needs them.
const REFRESH: Duration = Duration::from_secs(1);

const ACTIVATION_TIMEOUT: Duration = Duration::from_secs(5);

// 20 ms, in WASAPI's 100 ns units.
const BUFFER_DURATION: i64 = 200_000;

const FRAME_BYTES: usize = (CHANNELS * 4) as usize;

// The capture of everything but this app, beside the per-process ones, which are keyed by process ID.
const EVERYTHING: u32 = 0;

// WaitForMultipleObjects takes 64 handles at most, one of them the wake-up event.
const MAX_CAPTURES: usize = 63;

enum Command {
    Watch(bool),
    Capture(Option<Selection>),
    Quit,
}

struct Event(HANDLE);

// An event handle may be signaled and waited on from any thread.
unsafe impl Send for Event {}
unsafe impl Sync for Event {}

impl Event {
    fn new() -> Result<Event> {
        unsafe { CreateEventW(None, false, false, PCWSTR::null()) }.map(Event)
    }

    fn set(&self) {
        let _ = unsafe { SetEvent(self.0) };
    }
}

impl Drop for Event {
    fn drop(&mut self) {
        let _ = unsafe { CloseHandle(self.0) };
    }
}

/// Runs the captures on a thread of its own until dropped.
pub struct AppAudio {
    commands: mpsc::Sender<Command>,
    wake: Arc<Event>,
    thread: Option<JoinHandle<()>>,
}

impl AppAudio {
    pub fn start(apps: AppsCallback, frames: FrameCallback) -> std::result::Result<AppAudio, String> {
        let wake = Arc::new(Event::new().map_err(|error| format!("creating an event: {error}"))?);
        let (commands, receiver) = mpsc::channel();
        let (started, outcome) = mpsc::channel();
        let woken = wake.clone();

        let thread = thread::Builder::new()
            .name("bv-app-audio".into())
            .spawn(move || run(receiver, woken, started, apps, frames))
            .map_err(|error| format!("starting the application audio thread: {error}"))?;

        match outcome.recv() {
            Ok(Ok(())) => Ok(AppAudio { commands, wake, thread: Some(thread) }),
            Ok(Err(message)) => {
                let _ = thread.join();
                Err(message)
            }
            Err(_) => {
                let _ = thread.join();
                Err("the application audio thread stopped".into())
            }
        }
    }

    /// While watching, the list of applications playing is sent at once and on every change.
    pub fn watch(&self, watching: bool) {
        let _ = self.commands.send(Command::Watch(watching));
        self.wake.set();
    }

    pub fn capture(&self, selection: Option<Selection>) {
        let _ = self.commands.send(Command::Capture(selection));
        self.wake.set();
    }
}

impl Drop for AppAudio {
    fn drop(&mut self) {
        let _ = self.commands.send(Command::Quit);
        self.wake.set();

        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

fn run(
    receiver: mpsc::Receiver<Command>,
    wake: Arc<Event>,
    started: mpsc::Sender<std::result::Result<(), String>>,
    apps: AppsCallback,
    frames: FrameCallback,
) {
    if let Err(error) = unsafe { CoInitializeEx(None, COINIT_MULTITHREADED) }.ok() {
        let _ = started.send(Err(format!("starting COM: {error}")));
        return;
    }

    match unsafe { CoCreateInstance::<_, IMMDeviceEnumerator>(&MMDeviceEnumerator, None, CLSCTX_ALL) } {
        Ok(devices) => {
            let _ = started.send(Ok(()));

            let mut state = State {
                devices,
                captures: HashMap::new(),
                failed: HashSet::new(),
                processes: HashMap::new(),
                selection: None,
                watching: false,
                sent: None,
                refreshed: None,
                own_key: own_key(),
                apps,
                mixer: Mixer::new(frames),
            };

            state.run(&receiver, &wake);
        }
        Err(error) => {
            let _ = started.send(Err(format!("listing the audio devices: {error}")));
        }
    }

    unsafe { CoUninitialize() };
}

struct Capture {
    client: IAudioClient,
    capture: IAudioCaptureClient,
    event: Event,
}

impl Drop for Capture {
    fn drop(&mut self) {
        let _ = unsafe { self.client.Stop() };
    }
}

struct State {
    devices: IMMDeviceEnumerator,
    captures: HashMap<u32, Capture>,

    // Processes whose sound could not be captured, not tried again while they play.
    failed: HashSet<u32>,

    // What each process with an audio session is, None for one that cannot be looked at.
    processes: HashMap<u32, Option<App>>,

    selection: Option<Selection>,
    watching: bool,
    sent: Option<Vec<App>>,
    refreshed: Option<Instant>,
    own_key: Option<String>,
    apps: AppsCallback,
    mixer: Mixer,
}

impl State {
    fn run(&mut self, receiver: &mpsc::Receiver<Command>, wake: &Event) {
        loop {
            let mut handles = vec![wake.0];
            handles.extend(self.captures.values().map(|capture| capture.event.0));

            let timeout = if self.watching || self.selection.is_some() { REFRESH.as_millis() as u32 } else { INFINITE };
            let _ = unsafe { WaitForMultipleObjects(&handles, false, timeout) };

            loop {
                match receiver.try_recv() {
                    Ok(Command::Watch(watching)) => {
                        self.watching = watching;
                        self.sent = None;
                        self.refreshed = None;
                    }
                    Ok(Command::Capture(selection)) => {
                        self.selection = selection;
                        self.refreshed = None;
                    }
                    Ok(Command::Quit) | Err(TryRecvError::Disconnected) => return,
                    Err(TryRecvError::Empty) => break,
                }
            }

            self.read();

            if self.refreshed.is_none_or(|at| at.elapsed() >= REFRESH) {
                self.refresh();
            }
        }
    }

    fn read(&mut self) {
        let mut broken = Vec::new();

        for (id, capture) in &self.captures {
            if read(*id, capture, &mut self.mixer).is_err() {
                broken.push(*id);
            }
        }

        for id in broken {
            self.captures.remove(&id);
            self.mixer.remove(id);
        }
    }

    fn refresh(&mut self) {
        self.refreshed = Some(Instant::now());

        let sessions = if self.watching || matches!(self.selection, Some(Selection::Apps(_))) { sessions(&self.devices) } else { HashMap::new() };

        self.processes.retain(|pid, _| sessions.contains_key(pid));
        self.failed.retain(|pid| sessions.contains_key(pid));

        for pid in sessions.keys() {
            self.processes.entry(*pid).or_insert_with(|| app_of(*pid));
        }

        self.update_captures(&sessions);
        self.send_apps(&sessions);
    }

    /// Another application's process; None for this one and its other instances, so a call is never
    /// heard twice.
    fn other_app(&self, pid: u32) -> Option<&App> {
        let app = self.processes.get(&pid)?.as_ref()?;

        if pid == std::process::id() || Some(&app.key) == self.own_key.as_ref() {
            return None;
        }

        Some(app)
    }

    fn update_captures(&mut self, sessions: &HashMap<u32, bool>) {
        let wanted: HashMap<u32, (u32, PROCESS_LOOPBACK_MODE)> = match self.selection.as_ref() {
            None => HashMap::new(),
            Some(Selection::All) => HashMap::from([(EVERYTHING, (std::process::id(), PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE))]),
            Some(selection @ Selection::Apps(_)) => sessions
                .keys()
                .filter(|pid| self.other_app(**pid).is_some_and(|app| selection.includes(&app.key)))
                .map(|pid| (*pid, (*pid, PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE)))
                .collect(),
        };

        let stale: Vec<u32> = self.captures.keys().filter(|id| !wanted.contains_key(id)).copied().collect();

        for id in stale {
            self.captures.remove(&id);
            self.mixer.remove(id);
        }

        for (id, (pid, mode)) in wanted {
            if self.captures.contains_key(&id) || self.failed.contains(&id) || self.captures.len() >= MAX_CAPTURES {
                continue;
            }

            // A process that cannot be captured is left out; the others still are.
            match capture(pid, mode) {
                Ok(capture) => {
                    self.captures.insert(id, capture);
                }
                Err(_) if id != EVERYTHING => {
                    self.failed.insert(id);
                }
                Err(_) => {}
            }
        }
    }

    fn send_apps(&mut self, sessions: &HashMap<u32, bool>) {
        if !self.watching {
            return;
        }

        let mut apps: Vec<App> = Vec::new();

        for (pid, active) in sessions {
            let Some(app) = self.other_app(*pid).filter(|_| *active) else { continue };

            if !apps.iter().any(|listed| listed.key == app.key) {
                apps.push(app.clone());
            }
        }

        apps.sort_by(|a, b| a.name.to_lowercase().cmp(&b.name.to_lowercase()).then_with(|| a.key.cmp(&b.key)));

        if self.sent.as_ref() == Some(&apps) {
            return;
        }

        self.sent = Some(apps.clone());
        (self.apps)(apps);
    }
}

/// The processes with an audio session on any output device, and whether each is playing now.
fn sessions(devices: &IMMDeviceEnumerator) -> HashMap<u32, bool> {
    let mut found = HashMap::new();

    let mut list = || -> Result<()> {
        let outputs = unsafe { devices.EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE) }?;

        for index in 0..unsafe { outputs.GetCount() }? {
            let Ok(device) = (unsafe { outputs.Item(index) }) else { continue };
            let Ok(manager) = (unsafe { device.Activate::<IAudioSessionManager2>(CLSCTX_ALL, None) }) else { continue };
            let Ok(sessions) = (unsafe { manager.GetSessionEnumerator() }) else { continue };

            for index in 0..unsafe { sessions.GetCount() }.unwrap_or(0) {
                let Ok(session) = (unsafe { sessions.GetSession(index) }) else { continue };
                let Ok(session) = session.cast::<IAudioSessionControl2>() else { continue };

                // S_OK for the system's sounds, S_FALSE for others.
                if unsafe { session.IsSystemSoundsSession() } == HRESULT(0) {
                    continue;
                }

                let Ok(pid) = (unsafe { session.GetProcessId() }) else { continue };
                let Ok(state) = (unsafe { session.GetState() }) else { continue };

                if pid == 0 || state == AudioSessionStateExpired {
                    continue;
                }

                *found.entry(pid).or_insert(false) |= state == AudioSessionStateActive;
            }
        }

        Ok(())
    };

    let _ = list();
    found
}

/// One entry for every process of an application, keyed by its program's file name.
fn app_of(pid: u32) -> Option<App> {
    let path = image_path(pid)?;
    let file = Path::new(&path);
    let key = file.file_name()?.to_string_lossy().to_lowercase();
    let name = description(&path).unwrap_or_else(|| file.file_stem().map(|stem| stem.to_string_lossy().into_owned()).unwrap_or_else(|| key.clone()));

    Some(App { key, name, icon: path })
}

fn own_key() -> Option<String> {
    std::env::current_exe().ok()?.file_name().map(|name| name.to_string_lossy().to_lowercase())
}

fn image_path(pid: u32) -> Option<String> {
    let process = unsafe { OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, false, pid) }.ok()?;
    let mut buffer = vec![0u16; 32_768];
    let mut size = buffer.len() as u32;
    let found = unsafe { QueryFullProcessImageNameW(process, PROCESS_NAME_WIN32, PWSTR(buffer.as_mut_ptr()), &mut size) };
    let _ = unsafe { CloseHandle(process) };

    found.ok()?;
    Some(String::from_utf16_lossy(&buffer[..size as usize]))
}

/// The program's own description of itself ("Mozilla Firefox" for firefox.exe), if it has one.
fn description(path: &str) -> Option<String> {
    let path = HSTRING::from(path);
    let size = unsafe { GetFileVersionInfoSizeW(&path, None) };

    if size == 0 {
        return None;
    }

    let mut data = vec![0u8; size as usize];
    unsafe { GetFileVersionInfoW(&path, None, size, data.as_mut_ptr().cast()) }.ok()?;

    let mut value = std::ptr::null_mut();
    let mut length = 0u32;

    if !unsafe { VerQueryValueW(data.as_ptr().cast(), w!("\\VarFileInfo\\Translation"), &mut value, &mut length) }.as_bool() || length < 4 {
        return None;
    }

    let [language, code_page] = unsafe { value.cast::<[u16; 2]>().read_unaligned() };
    let query = HSTRING::from(format!("\\StringFileInfo\\{language:04x}{code_page:04x}\\FileDescription"));

    if !unsafe { VerQueryValueW(data.as_ptr().cast(), &query, &mut value, &mut length) }.as_bool() || length == 0 {
        return None;
    }

    let characters: Vec<u16> = (0..length as usize).map(|index| unsafe { value.cast::<u16>().add(index).read_unaligned() }).collect();
    let text = String::from_utf16_lossy(&characters).trim_end_matches('\0').trim().to_owned();

    (!text.is_empty()).then_some(text)
}

#[implement(IActivateAudioInterfaceCompletionHandler, IAgileObject)]
struct Activation {
    done: mpsc::Sender<()>,
}

impl IActivateAudioInterfaceCompletionHandler_Impl for Activation_Impl {
    fn ActivateCompleted(&self, _operation: Ref<IActivateAudioInterfaceAsyncOperation>) -> Result<()> {
        let _ = self.done.send(());
        Ok(())
    }
}

impl IAgileObject_Impl for Activation_Impl {}

/// The sound of a process and its children, or of everything but them.
fn capture(pid: u32, mode: PROCESS_LOOPBACK_MODE) -> Result<Capture> {
    let mut params = AUDIOCLIENT_ACTIVATION_PARAMS {
        ActivationType: AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK,
        Anonymous: AUDIOCLIENT_ACTIVATION_PARAMS_0 {
            ProcessLoopbackParams: AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS { TargetProcessId: pid, ProcessLoopbackMode: mode },
        },
    };

    let variant = PROPVARIANT {
        Anonymous: PROPVARIANT_0 {
            Anonymous: ManuallyDrop::new(PROPVARIANT_0_0 {
                vt: VT_BLOB,
                wReserved1: 0,
                wReserved2: 0,
                wReserved3: 0,
                Anonymous: PROPVARIANT_0_0_0 {
                    blob: BLOB {
                        cbSize: size_of::<AUDIOCLIENT_ACTIVATION_PARAMS>() as u32,
                        pBlobData: (&raw mut params).cast(),
                    },
                },
            }),
        },
    };

    let (done, finished) = mpsc::channel();
    let handler: IActivateAudioInterfaceCompletionHandler = Activation { done }.into();
    let operation = unsafe { ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, &IAudioClient::IID, Some(&variant), &handler) }?;

    finished.recv_timeout(ACTIVATION_TIMEOUT).map_err(|_| Error::from_hresult(E_FAIL))?;

    let mut result = HRESULT(0);
    let mut activated: Option<IUnknown> = None;
    unsafe { operation.GetActivateResult(&mut result, &mut activated) }?;
    result.ok()?;

    let client: IAudioClient = activated.ok_or_else(|| Error::from_hresult(E_NOINTERFACE))?.cast()?;

    // Process loopback has no format of its own: the engine converts to the one asked for.
    let format = WAVEFORMATEX {
        wFormatTag: WAVE_FORMAT_IEEE_FLOAT as u16,
        nChannels: CHANNELS as u16,
        nSamplesPerSec: RATE,
        nAvgBytesPerSec: RATE * FRAME_BYTES as u32,
        nBlockAlign: FRAME_BYTES as u16,
        wBitsPerSample: 32,
        cbSize: 0,
    };

    let flags = AUDCLNT_STREAMFLAGS_LOOPBACK
        | AUDCLNT_STREAMFLAGS_EVENTCALLBACK
        | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
        | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;

    unsafe { client.Initialize(AUDCLNT_SHAREMODE_SHARED, flags, BUFFER_DURATION, 0, &format, None) }?;

    let event = Event::new()?;
    unsafe { client.SetEventHandle(event.0) }?;

    let capture: IAudioCaptureClient = unsafe { client.GetService() }?;
    unsafe { client.Start() }?;

    Ok(Capture { client, capture, event })
}

fn read(id: u32, capture: &Capture, mixer: &mut Mixer) -> Result<()> {
    loop {
        if unsafe { capture.capture.GetNextPacketSize() }? == 0 {
            return Ok(());
        }

        let mut data = std::ptr::null_mut();
        let mut frames = 0u32;
        let mut flags = 0u32;
        unsafe { capture.capture.GetBuffer(&mut data, &mut frames, &mut flags, None, None) }?;

        let length = frames as usize * FRAME_BYTES;

        if flags & AUDCLNT_BUFFERFLAGS_SILENT.0 as u32 != 0 || data.is_null() {
            mixer.push(id, &vec![0u8; length]);
        } else {
            mixer.push(id, unsafe { std::slice::from_raw_parts(data, length) });
        }

        unsafe { capture.capture.ReleaseBuffer(frames) }?;
    }
}
