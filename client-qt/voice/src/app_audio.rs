// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

//! What other applications play, through PipeWire: the list of those playing, and their sound mixed
//! into 10 ms stereo frames.

use std::cell::RefCell;
use std::collections::{HashMap, VecDeque};
use std::rc::Rc;
use std::sync::mpsc;
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use pipewire as pw;
use pw::properties::properties;
use pw::registry::GlobalObject;
use pw::spa;
use pw::spa::utils::dict::DictRef;
use pw::types::ObjectType;

pub const RATE: u32 = 48000;
pub const CHANNELS: u32 = 2;
pub const FRAME_SAMPLES: usize = (RATE / 100 * CHANNELS) as usize;

const PLAYBACK_CLASS: &str = "Stream/Output/Audio";

// A stream that sent nothing for this long has paused, and is no longer waited for.
const IDLE: Duration = Duration::from_millis(200);

// The most one stream may get ahead while another lags: past it the lagging one is filled with silence.
const MAX_LAG_SAMPLES: usize = FRAME_SAMPLES * 10;

const MAX_QUEUED_SAMPLES: usize = FRAME_SAMPLES * 50;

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
    fn includes(&self, key: &str) -> bool {
        match self {
            Self::All => true,
            Self::Apps(keys) => keys.iter().any(|wanted| wanted == key),
        }
    }
}

pub type AppsCallback = Box<dyn Fn(Vec<App>) + Send>;

/// Gets every mixed frame: `FRAME_SAMPLES` interleaved stereo samples at 48 kHz.
pub type FrameCallback = Box<dyn FnMut(&[i16]) + Send>;

enum Command {
    Watch(bool),
    Capture(Option<Selection>),
    Quit,
}

/// Runs PipeWire on a thread of its own until dropped.
pub struct AppAudio {
    commands: pw::channel::Sender<Command>,
    thread: Option<JoinHandle<()>>,
}

impl AppAudio {
    pub fn start(apps: AppsCallback, frames: FrameCallback) -> Result<AppAudio, String> {
        let (commands, receiver) = pw::channel::channel();
        let (started, outcome) = mpsc::channel();

        let thread = thread::Builder::new()
            .name("bv-app-audio".into())
            .spawn(move || run(receiver, started, apps, frames))
            .map_err(|error| format!("starting the application audio thread: {error}"))?;

        match outcome.recv() {
            Ok(Ok(())) => Ok(AppAudio { commands, thread: Some(thread) }),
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
    }

    pub fn capture(&self, selection: Option<Selection>) {
        let _ = self.commands.send(Command::Capture(selection));
    }
}

impl Drop for AppAudio {
    fn drop(&mut self) {
        let _ = self.commands.send(Command::Quit);

        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

struct Playback {
    serial: String,
    app: App,
}

struct Capture {
    stream: pw::stream::StreamRc,
    _listener: pw::stream::StreamListener<()>,
}

type Props = HashMap<String, String>;

// What tells an application apart; native PipeWire clients put it on the client rather than the node.
const KEPT: [&str; 8] = [
    "application.name",
    "application.process.id",
    "application.process.binary",
    "application.icon-name",
    "node.name",
    "object.serial",
    "client.id",
    "pipewire.sec.pid",
];

struct Node {
    _proxy: pw::node::Node,
    _listener: pw::node::NodeListener,
    props: Option<Props>,
}

struct Client {
    _proxy: pw::client::Client,
    _listener: pw::client::ClientListener,
    props: Option<Props>,
}

struct State {
    core: pw::core::CoreRc,
    nodes: HashMap<u32, Node>,
    clients: HashMap<u32, Client>,
    captures: HashMap<u32, Capture>,
    selection: Option<Selection>,
    watching: bool,
    sent: Option<Vec<App>>,
    own_binary: Option<String>,
    apps: AppsCallback,
    mixer: Rc<RefCell<Mixer>>,
}

fn run(
    receiver: pw::channel::Receiver<Command>,
    started: mpsc::Sender<Result<(), String>>,
    apps: AppsCallback,
    frames: FrameCallback,
) {
    pw::init();

    let setup = || -> Result<_, pw::Error> {
        let main_loop = pw::main_loop::MainLoopRc::new(None)?;
        let context = pw::context::ContextRc::new(&main_loop, None)?;
        let core = context.connect_rc(None)?;
        let registry = core.get_registry_rc()?;
        Ok((main_loop, context, core, registry))
    };

    let (main_loop, _context, core, registry) = match setup() {
        Ok(objects) => objects,
        Err(error) => {
            let _ = started.send(Err(format!("connecting to PipeWire: {error}")));
            return;
        }
    };

    let state = Rc::new(RefCell::new(State {
        core,
        nodes: HashMap::new(),
        clients: HashMap::new(),
        captures: HashMap::new(),
        selection: None,
        watching: false,
        sent: None,
        own_binary: std::env::current_exe().ok().and_then(|path| path.file_name().map(|name| name.to_string_lossy().into_owned())),
        apps,
        mixer: Rc::new(RefCell::new(Mixer::new(frames))),
    }));

    let registry_weak = registry.downgrade();
    let added = Rc::downgrade(&state);
    let removed = Rc::downgrade(&state);

    let _registry_listener = registry
        .add_listener_local()
        .global(move |global| {
            if let (Some(registry), Some(state)) = (registry_weak.upgrade(), added.upgrade()) {
                global_added(&state, &registry, global);
            }
        })
        .global_remove(move |id| {
            if let Some(state) = removed.upgrade() {
                global_removed(&state, id);
            }
        })
        .register();

    let commands_state = Rc::downgrade(&state);
    let quitting = main_loop.downgrade();

    let _receiver = receiver.attach(main_loop.loop_(), move |command| {
        let Some(state) = commands_state.upgrade() else { return };

        match command {
            Command::Watch(watching) => {
                let mut current = state.borrow_mut();
                current.watching = watching;
                current.sent = None;
                drop(current);
                send_apps(&state);
            }
            Command::Capture(selection) => {
                state.borrow_mut().selection = selection;
                update_captures(&state);
            }
            Command::Quit => {
                if let Some(main_loop) = quitting.upgrade() {
                    main_loop.quit();
                }
            }
        }
    });

    let _ = started.send(Ok(()));
    main_loop.run();

    let mut current = state.borrow_mut();
    current.captures.clear();
    current.nodes.clear();
    current.clients.clear();
}

fn global_added(state: &Rc<RefCell<State>>, registry: &pw::registry::RegistryRc, global: &GlobalObject<&DictRef>) {
    let id = global.id;

    match global.type_ {
        ObjectType::Node if global.props.is_some_and(|props| props.get("media.class") == Some(PLAYBACK_CLASS)) => {
            let Ok(proxy) = registry.bind::<pw::node::Node, _>(global) else { return };
            let weak = Rc::downgrade(state);

            // The global carries only some of the properties; all of them come with the info.
            let listener = proxy
                .add_listener_local()
                .info(move |info| {
                    if info.change_mask().contains(pw::node::NodeChangeMask::PROPS) {
                        let Some(state) = weak.upgrade() else { return };

                        if let Some(node) = state.borrow_mut().nodes.get_mut(&id) {
                            node.props = info.props().map(keep);
                        }

                        changed(&state);
                    }
                })
                .register();

            state.borrow_mut().nodes.insert(id, Node { _proxy: proxy, _listener: listener, props: None });
        }
        ObjectType::Client => {
            let Ok(proxy) = registry.bind::<pw::client::Client, _>(global) else { return };
            let weak = Rc::downgrade(state);

            let listener = proxy
                .add_listener_local()
                .info(move |info| {
                    if info.change_mask().contains(pw::client::ClientChangeMask::PROPS) {
                        let Some(state) = weak.upgrade() else { return };

                        if let Some(client) = state.borrow_mut().clients.get_mut(&id) {
                            client.props = info.props().map(keep);
                        }

                        changed(&state);
                    }
                })
                .register();

            state.borrow_mut().clients.insert(id, Client { _proxy: proxy, _listener: listener, props: None });
        }
        _ => {}
    }
}

fn global_removed(state: &Rc<RefCell<State>>, id: u32) {
    let removed = {
        let mut current = state.borrow_mut();
        current.nodes.remove(&id).is_some() || current.clients.remove(&id).is_some()
    };

    if removed {
        changed(state);
    }
}

fn changed(state: &Rc<RefCell<State>>) {
    update_captures(state);
    send_apps(state);
}

fn keep(props: &DictRef) -> Props {
    KEPT.iter().filter_map(|key| props.get(key).map(|value| ((*key).to_owned(), value.to_owned()))).collect()
}

/// The streams other applications play, by node.
fn playbacks(state: &State) -> HashMap<u32, Playback> {
    state.nodes.iter().filter_map(|(id, node)| Some((*id, playback_of(state, node.props.as_ref()?)?))).collect()
}

/// None for this app's own playback, also of its other instances, so a call is never heard twice.
fn playback_of(state: &State, node: &Props) -> Option<Playback> {
    let client_id = node.get("client.id").and_then(|id| id.parse::<u32>().ok());
    let client = client_id.and_then(|id| state.clients.get(&id)).and_then(|client| client.props.as_ref());

    let get = |key: &str| {
        let own = node.get(key).filter(|value| !value.is_empty());
        own.or_else(|| client.and_then(|client| client.get(key)).filter(|value| !value.is_empty())).map(String::as_str)
    };

    let ours = std::process::id().to_string();
    let pids = [node.get("application.process.id"), client.and_then(|client| client.get("application.process.id")), client.and_then(|client| client.get("pipewire.sec.pid"))];

    if pids.into_iter().flatten().any(|pid| *pid == ours) {
        return None;
    }

    let serial = node.get("object.serial")?.clone();
    let binary = get("application.process.binary");

    if binary.is_some() && binary == state.own_binary.as_deref() {
        return None;
    }

    let name = get("application.name");
    let node_name = get("node.name");

    // An application often plays from several processes and streams: one entry for all of them.
    let key = binary.or(name).or(node_name)?.to_owned();
    let display = name.or(binary).or(node_name)?.to_owned();
    let icon = get("application.icon-name").or(binary).unwrap_or_default().to_owned();

    Some(Playback { serial, app: App { key, name: display, icon } })
}

fn send_apps(state: &Rc<RefCell<State>>) {
    let mut current = state.borrow_mut();

    if !current.watching {
        return;
    }

    let mut apps: Vec<App> = Vec::new();

    for playback in playbacks(&current).into_values() {
        if !apps.iter().any(|app| app.key == playback.app.key) {
            apps.push(playback.app.clone());
        }
    }

    apps.sort_by(|a, b| a.name.to_lowercase().cmp(&b.name.to_lowercase()).then_with(|| a.key.cmp(&b.key)));

    if current.sent.as_ref() == Some(&apps) {
        return;
    }

    current.sent = Some(apps.clone());
    (current.apps)(apps);
}

/// Captures exactly the playing streams the selection includes.
fn update_captures(state: &Rc<RefCell<State>>) {
    let mut current = state.borrow_mut();

    let wanted: HashMap<u32, String> = match current.selection.as_ref() {
        Some(selection) => playbacks(&current)
            .into_iter()
            .filter(|(_, playback)| selection.includes(&playback.app.key))
            .map(|(id, playback)| (id, playback.serial))
            .collect(),
        None => HashMap::new(),
    };

    let stale: Vec<u32> = current.captures.keys().filter(|id| !wanted.contains_key(id)).copied().collect();

    for id in stale {
        current.captures.remove(&id);
        current.mixer.borrow_mut().remove(id);
    }

    for (id, serial) in wanted {
        if current.captures.contains_key(&id) {
            continue;
        }

        // A stream that cannot be captured is left out; the others still are.
        if let Ok(capture) = capture(&current.core, &current.mixer, id, &serial) {
            current.captures.insert(id, capture);
        }
    }
}

fn capture(core: &pw::core::CoreRc, mixer: &Rc<RefCell<Mixer>>, id: u32, serial: &str) -> Result<Capture, pw::Error> {
    let props = properties! {
        *pw::keys::MEDIA_TYPE => "Audio",
        *pw::keys::MEDIA_CATEGORY => "Capture",
        *pw::keys::MEDIA_ROLE => "Screen",
        *pw::keys::NODE_NAME => "binguschat-application-audio",
        *pw::keys::TARGET_OBJECT => serial,
        "node.dont-reconnect" => "true",
    };

    let stream = pw::stream::StreamRc::new(core.clone(), "binguschat-application-audio", props)?;
    let mixer = mixer.clone();

    let listener = stream
        .add_local_listener_with_user_data(())
        .process(move |stream, _| {
            let Some(mut buffer) = stream.dequeue_buffer() else { return };
            let datas = buffer.datas_mut();

            let Some(data) = datas.first_mut() else { return };
            let offset = data.chunk().offset() as usize;
            let size = data.chunk().size() as usize;

            let Some(bytes) = data.data() else { return };
            let Some(bytes) = bytes.get(offset..offset + size) else { return };

            mixer.borrow_mut().push(id, bytes);
        })
        .register()?;

    let format = format_pod();
    let mut params = [spa::pod::Pod::from_bytes(&format).expect("a valid format")];

    stream.connect(
        spa::utils::Direction::Input,
        None,
        pw::stream::StreamFlags::AUTOCONNECT | pw::stream::StreamFlags::MAP_BUFFERS,
        &mut params,
    )?;

    Ok(Capture { stream, _listener: listener })
}

/// 48 kHz stereo floats: PipeWire converts what each application plays.
fn format_pod() -> Vec<u8> {
    let mut info = spa::param::audio::AudioInfoRaw::new();
    info.set_format(spa::param::audio::AudioFormat::F32LE);
    info.set_rate(RATE);
    info.set_channels(CHANNELS);

    let mut position = [0; spa::sys::SPA_AUDIO_MAX_CHANNELS as usize];
    position[0] = spa::sys::SPA_AUDIO_CHANNEL_FL;
    position[1] = spa::sys::SPA_AUDIO_CHANNEL_FR;
    info.set_position(position);

    let object = spa::pod::Object {
        type_: spa::utils::SpaTypes::ObjectParamFormat.as_raw(),
        id: spa::param::ParamType::EnumFormat.as_raw(),
        properties: info.into(),
    };

    spa::pod::serialize::PodSerializer::serialize(std::io::Cursor::new(Vec::new()), &spa::pod::Value::Object(object))
        .expect("a serializable format")
        .0
        .into_inner()
}

impl Drop for Capture {
    fn drop(&mut self) {
        let _ = self.stream.disconnect();
    }
}

struct Queue {
    samples: VecDeque<f32>,
    last: Instant,
}

/// Every stream runs in the same graph, so they deliver at the same pace: a frame goes out once
/// each stream still playing has one.
struct Mixer {
    queues: HashMap<u32, Queue>,
    output: FrameCallback,
    mixed: Vec<f32>,
    frame: Vec<i16>,
}

impl Mixer {
    fn new(output: FrameCallback) -> Self {
        Self { queues: HashMap::new(), output, mixed: vec![0.0; FRAME_SAMPLES], frame: vec![0; FRAME_SAMPLES] }
    }

    fn push(&mut self, id: u32, bytes: &[u8]) {
        let queue = self.queues.entry(id).or_insert_with(|| Queue { samples: VecDeque::new(), last: Instant::now() });

        queue.samples.extend(bytes.as_chunks::<4>().0.iter().map(|sample| f32::from_le_bytes(*sample)));
        queue.last = Instant::now();

        if queue.samples.len() > MAX_QUEUED_SAMPLES {
            let excess = queue.samples.len() - MAX_QUEUED_SAMPLES;
            queue.samples.drain(..excess);
        }

        self.drain();
    }

    fn remove(&mut self, id: u32) {
        self.queues.remove(&id);
        self.drain();
    }

    fn drain(&mut self) {
        let now = Instant::now();

        for queue in self.queues.values_mut() {
            if now.duration_since(queue.last) > IDLE {
                queue.samples.clear();
            }
        }

        loop {
            let playing = || self.queues.values().filter(|queue| now.duration_since(queue.last) <= IDLE);

            let Some(fewest) = playing().map(|queue| queue.samples.len()).min() else { return };
            let most = playing().map(|queue| queue.samples.len()).max().unwrap_or(0);

            if fewest < FRAME_SAMPLES && most < MAX_LAG_SAMPLES {
                return;
            }

            self.mixed.fill(0.0);

            for queue in self.queues.values_mut().filter(|queue| now.duration_since(queue.last) <= IDLE) {
                let count = queue.samples.len().min(FRAME_SAMPLES);

                for (mixed, sample) in self.mixed.iter_mut().zip(queue.samples.drain(..count)) {
                    *mixed += sample;
                }
            }

            for (out, mixed) in self.frame.iter_mut().zip(&self.mixed) {
                *out = (mixed.clamp(-1.0, 1.0) * f32::from(i16::MAX)) as i16;
            }

            (self.output)(&self.frame);
        }
    }
}
