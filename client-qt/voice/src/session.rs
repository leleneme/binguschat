// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

use std::collections::HashMap;
use std::sync::Arc;
use std::time::Duration;

use livekit::options::{self, AudioEncoding, DegradationPreference, TrackPublishOptions, VideoCodec, VideoEncoding, VideoPreset};
use livekit::prelude::*;
use livekit::track::VideoQuality;
use livekit::webrtc::audio_source::native::NativeAudioSource;
use livekit::webrtc::audio_source::{AudioSourceOptions, RtcAudioSource};
use livekit::webrtc::video_source::native::NativeVideoSource;
use livekit::webrtc::video_source::{RtcVideoSource, VideoResolution};
use livekit::DisconnectReason;
use tokio::runtime::Handle;
use tokio::task::AbortHandle;
use tokio::time::{self, MissedTickBehavior};

use crate::app_audio;
use crate::audio;
use crate::engine::{Quality, ScreenAudioOptions, Shared, State, WatchKey};
use crate::event::{ErrorCode, Event, Source, TrackInfo};
use crate::video::{self, CameraOptions, LocalOptions, LocalVideo, ScreenOptions};

// livekit.TrackSource values in the permission's list of publishable sources.
const CAMERA_SOURCE: i32 = 1;
const MICROPHONE_SOURCE: i32 = 2;
const SCREEN_SOURCE: i32 = 3;
const SCREEN_AUDIO_SOURCE: i32 = 4;
const LEVEL_INTERVAL: Duration = Duration::from_millis(100);

struct PublishedVideo {
    publication: LocalTrackPublication,
    options: LocalOptions,
    input: Arc<LocalVideo>,
}

struct ScreenAudio {
    publication: LocalTrackPublication,
    kbps: u32,
}

struct WatchedVideo {
    sid: TrackSid,
    task: AbortHandle,
}

struct Microphone {
    publication: LocalTrackPublication,
    level_task: AbortHandle,
}

struct RemoteAudio {
    track: RemoteAudioTrack,
    identity: String,
    screen: bool,
}

pub struct Session {
    generation: u64,
    task: AbortHandle,
    room: Option<Arc<Room>>,
    microphone: Option<Microphone>,
    microphone_publishing: bool,
    remote_audio: HashMap<String, RemoteAudio>,
    camera: Option<PublishedVideo>,
    camera_busy: bool,
    screen: Option<PublishedVideo>,
    screen_busy: bool,
    screen_audio: Option<ScreenAudio>,
    screen_audio_busy: bool,
    remote_video: HashMap<WatchKey, WatchedVideo>,
}

impl Session {
    fn new(generation: u64, task: AbortHandle) -> Self {
        Self {
            generation,
            task,
            room: None,
            microphone: None,
            microphone_publishing: false,
            remote_audio: HashMap::new(),
            camera: None,
            camera_busy: false,
            screen: None,
            screen_busy: false,
            screen_audio: None,
            screen_audio_busy: false,
            remote_video: HashMap::new(),
        }
    }

    fn published(&mut self, source: Source) -> &mut Option<PublishedVideo> {
        if source == Source::Screen { &mut self.screen } else { &mut self.camera }
    }

    fn busy(&mut self, source: Source) -> &mut bool {
        if source == Source::Screen { &mut self.screen_busy } else { &mut self.camera_busy }
    }

    /// Stops the session's tasks and hands back the room, if one was joined, to be closed.
    pub fn into_room(self) -> Option<Arc<Room>> {
        self.task.abort();

        if let Some(microphone) = &self.microphone {
            microphone.level_task.abort();
        }

        for video in [&self.camera, &self.screen].into_iter().flatten() {
            video.input.retire();
        }

        for watched in self.remote_video.values() {
            watched.task.abort();
        }

        self.room
    }
}

pub fn start(runtime: &Handle, shared: &Arc<Shared>, url: String, token: String) {
    let previous = {
        let mut state = shared.state();
        state.generation += 1;
        let generation = state.generation;

        let task = runtime.spawn(run(shared.clone(), generation, url, token));
        state.session.replace(Session::new(generation, task.abort_handle()))
    };

    if let Some(room) = previous.and_then(Session::into_room) {
        runtime.spawn(async move {
            let _ = room.close().await;
        });
    }
}

pub fn stop(runtime: &Handle, shared: &Arc<Shared>) {
    let session = {
        let mut state = shared.state();
        state.generation += 1;
        state.session.take()
    };

    let Some(session) = session else { return };
    let room = session.into_room();
    let emitter = shared.emitter.clone();

    runtime.spawn(async move {
        if let Some(room) = room {
            let _ = room.close().await;
        }

        emitter.emit(Event::Disconnected { reason: "client".into() });
    });
}

pub fn set_microphone_muted(shared: &Shared, muted: bool) {
    let publication = {
        let mut state = shared.state();
        state.microphone_muted = muted;

        let microphone = state.session.as_ref().and_then(|session| session.microphone.as_ref());
        microphone.map(|microphone| microphone.publication.clone())
    };

    // Muting calls into webrtc, which can block: not under the lock.
    if let Some(publication) = publication {
        apply_mute(&publication, muted);
    }
}

/// Remote audio tracks are disabled, not unsubscribed: it takes effect at once, needs no
/// signalling, and the tracks are enabled again later without renegotiating.
pub fn set_deafened(shared: &Shared, deafened: bool) {
    let tracks: Vec<RemoteAudioTrack> = {
        let mut state = shared.state();
        state.deafened = deafened;

        match state.session.as_ref() {
            Some(session) => session.remote_audio.values().map(|audio| audio.track.clone()).collect(),
            None => Vec::new(),
        }
    };

    for track in tracks {
        apply_deafen(&track, deafened);
    }
}

/// Kept for later calls too.
pub fn set_screen_volume(shared: &Shared, identity: String, volume: f64) {
    set_volume(shared, identity, volume, true);
}

/// Kept for later calls too, and applied to the microphone however it is heard.
pub fn set_member_volume(shared: &Shared, identity: String, volume: f64) {
    set_volume(shared, identity, volume, false);
}

fn set_volume(shared: &Shared, identity: String, volume: f64, screen: bool) {
    let tracks: Vec<RemoteAudioTrack> = {
        let mut state = shared.state();

        let tracks = match state.session.as_ref() {
            Some(session) => session
                .remote_audio
                .values()
                .filter(|audio| audio.screen == screen && audio.identity == identity)
                .map(|audio| audio.track.clone())
                .collect(),
            None => Vec::new(),
        };

        state.volumes_mut(screen).insert(identity.clone(), volume);
        tracks
    };

    for track in tracks {
        apply_volume(shared, &identity, screen, &track);
    }
}

/// Calls into webrtc, so not under the lock: applies until what is applied is current.
fn apply_volume(shared: &Shared, identity: &str, screen: bool, track: &RemoteAudioTrack) {
    let volume_of = || shared.state().volumes_mut(screen).get(identity).copied().unwrap_or(1.0);
    let mut volume = volume_of();

    loop {
        track.rtc_track().set_volume(volume);

        let current = volume_of();
        if current == volume {
            break;
        }

        volume = current;
    }
}

pub fn set_camera(runtime: &Handle, shared: &Arc<Shared>, options: Option<CameraOptions>) {
    let target = {
        let mut state = shared.state();
        state.camera = options;

        state.session.as_ref().and_then(|session| session.room.clone().map(|room| (session.generation, room)))
    };

    if let Some((generation, room)) = target {
        runtime.spawn(sync_video(shared.clone(), generation, room, Source::Camera));
    }
}

pub fn set_screen(runtime: &Handle, shared: &Arc<Shared>, options: Option<ScreenOptions>) {
    let target = {
        let mut state = shared.state();
        state.screen = options;

        state.session.as_ref().and_then(|session| session.room.clone().map(|room| (session.generation, room)))
    };

    if let Some((generation, room)) = target {
        runtime.spawn(sync_video(shared.clone(), generation, room, Source::Screen));
    }
}

pub fn set_screen_audio(runtime: &Handle, shared: &Arc<Shared>, options: Option<ScreenAudioOptions>) {
    let target = {
        let mut state = shared.state();
        state.screen_audio = options;

        state.session.as_ref().and_then(|session| session.room.clone().map(|room| (session.generation, room)))
    };

    if let Some((generation, room)) = target {
        runtime.spawn(sync_screen_audio(shared.clone(), generation, room));
    }
}

fn sync_published(shared: &Arc<Shared>, generation: u64, room: &Arc<Room>) {
    tokio::spawn(sync_video(shared.clone(), generation, room.clone(), Source::Camera));
    tokio::spawn(sync_video(shared.clone(), generation, room.clone(), Source::Screen));
    tokio::spawn(sync_screen_audio(shared.clone(), generation, room.clone()));
}

/// Keeps a wish to see a track, or None to drop it; the subscription follows once the track exists.
pub fn watch(runtime: &Handle, shared: &Arc<Shared>, key: WatchKey, quality: Option<Quality>) {
    let target = {
        let mut state = shared.state();

        match quality {
            Some(quality) => state.watches.insert(key.clone(), quality),
            None => state.watches.remove(&key),
        };

        state.session.as_ref().and_then(|session| session.room.clone())
    };

    let Some(room) = target else { return };
    let shared = shared.clone();

    runtime.spawn(async move {
        if let Some(participant) = find_participant(&room, &key.0) {
            reconcile_video(&shared, &participant, Some(key.1));

            if key.1 == Source::Screen {
                reconcile_audio(&shared, &participant);
            }
        }
    });
}

fn find_participant(room: &Room, identity: &str) -> Option<RemoteParticipant> {
    room.remote_participants().into_values().find(|participant| participant.identity().as_str() == identity)
}

fn quality_of(quality: Quality) -> VideoQuality {
    match quality {
        Quality::Low => VideoQuality::Low,
        Quality::Medium => VideoQuality::Medium,
        Quality::High => VideoQuality::High,
    }
}

/// Video is subscribed to only while it is watched, and so is screen audio with its screen; other
/// audio always.
fn reconcile_participant(shared: &Shared, participant: &RemoteParticipant) {
    reconcile_audio(shared, participant);
    reconcile_video(shared, participant, None);
}

fn reconcile_audio(shared: &Shared, participant: &RemoteParticipant) {
    let screen_watched = shared.state().watches.contains_key(&(participant.identity().to_string(), Source::Screen));

    for publication in participant.track_publications().into_values() {
        if publication.kind() != TrackKind::Audio {
            continue;
        }

        let wanted = source_of(publication.source()) != Source::ScreenAudio || screen_watched;

        if wanted != publication.is_subscribed() {
            publication.set_subscribed(wanted);
        }
    }
}

fn reconcile_video(shared: &Shared, participant: &RemoteParticipant, only: Option<Source>) {
    let identity = participant.identity().to_string();

    for publication in participant.track_publications().into_values() {
        let source = source_of(publication.source());

        if publication.kind() != TrackKind::Video || only.is_some_and(|only| only != source) {
            continue;
        }

        let wish = shared.state().watches.get(&(identity.clone(), source)).copied();

        match wish {
            Some(quality) => {
                if !publication.is_subscribed() {
                    publication.set_subscribed(true);
                }

                publication.set_video_quality(quality_of(quality));
            }
            None => {
                if publication.is_subscribed() {
                    publication.set_subscribed(false);
                }
            }
        }
    }
}

fn apply_mute(publication: &LocalTrackPublication, muted: bool) {
    if muted {
        publication.mute();
    } else {
        publication.unmute();
    }
}

fn apply_deafen(track: &RemoteAudioTrack, deafened: bool) {
    if deafened {
        track.disable();
    } else {
        track.enable();
    }
}

fn is_current(shared: &Shared, generation: u64) -> bool {
    shared.state().session.as_ref().is_some_and(|session| session.generation == generation)
}

fn end_session(shared: &Shared, generation: u64) {
    let mut state = shared.state();

    if state.session.as_ref().is_some_and(|session| session.generation == generation) {
        if let Some(session) = state.session.take() {
            drop(state);
            session.into_room();
        }
    }
}

async fn run(shared: Arc<Shared>, generation: u64, url: String, token: String) {
    // The call connects once the audio is ready: on some machines a call that connected first had no
    // audio at all. A failure is reported when the microphone is published.
    let preparing = shared.clone();
    let _ = tokio::task::spawn_blocking(move || audio::prepare(&preparing)).await;

    let mut options = RoomOptions::default();
    options.auto_subscribe = false;
    options.dynacast = true;

    let connected = Room::connect(&url, &token, options).await;

    let (room, mut events) = match connected {
        Ok(connected) => connected,
        Err(error) => {
            if is_current(&shared, generation) {
                end_session(&shared, generation);
                shared.emitter.error(ErrorCode::ConnectFailed, error.to_string());
                shared.emitter.emit(Event::Disconnected { reason: "connect_failed".into() });
            }

            return;
        }
    };

    let room = Arc::new(room);

    let joined = {
        let mut state = shared.state();

        match state.session.as_mut() {
            Some(session) if session.generation == generation => {
                session.room = Some(room.clone());
                true
            }
            _ => false,
        }
    };

    if !joined {
        let _ = room.close().await;
        return;
    }

    shared.emitter.emit(Event::Connected);

    for participant in room.remote_participants().into_values() {
        announce(&shared, &participant);
        reconcile_participant(&shared, &participant);
    }

    tokio::spawn(publish_microphone(shared.clone(), generation, room.clone()));
    sync_published(&shared, generation, &room);

    while let Some(event) = events.recv().await {
        if !is_current(&shared, generation) {
            return;
        }

        if !handle_event(&shared, generation, &room, event) {
            return;
        }
    }

    if is_current(&shared, generation) {
        end_session(&shared, generation);
        shared.emitter.emit(Event::Disconnected { reason: "connection_lost".into() });
    }
}

fn announce(shared: &Shared, participant: &RemoteParticipant) {
    let identity = participant.identity().to_string();
    shared.emitter.emit(Event::ParticipantJoined { identity: identity.clone() });

    for publication in participant.track_publications().into_values() {
        shared.emitter.emit(Event::TrackPublished(track_info(
            identity.clone(),
            publication.source(),
            publication.is_muted(),
            publication.dimension(),
        )));
    }
}

fn track_info(identity: String, source: TrackSource, muted: bool, dimension: TrackDimension) -> TrackInfo {
    let TrackDimension(width, height) = dimension;

    TrackInfo { identity, source: source_of(source), muted, width, height }
}

/// Returns false once the session is over.
fn handle_event(shared: &Arc<Shared>, generation: u64, room: &Arc<Room>, event: RoomEvent) -> bool {
    let emitter = &shared.emitter;

    match event {
        RoomEvent::ParticipantConnected(participant) => {
            emitter.emit(Event::ParticipantJoined { identity: participant.identity().to_string() });
            reconcile_participant(shared, &participant);
        }
        RoomEvent::ParticipantDisconnected(participant) => {
            emitter.emit(Event::ParticipantLeft { identity: participant.identity().to_string() });
        }
        RoomEvent::TrackPublished { publication, participant } => {
            emitter.emit(Event::TrackPublished(track_info(
                participant.identity().to_string(),
                publication.source(),
                publication.is_muted(),
                publication.dimension(),
            )));

            reconcile_participant(shared, &participant);
        }
        RoomEvent::TrackUnpublished { publication, participant } => {
            forget_watched(shared, &participant.identity().to_string(), &publication.sid());

            emitter.emit(Event::TrackUnpublished(track_info(
                participant.identity().to_string(),
                publication.source(),
                publication.is_muted(),
                publication.dimension(),
            )));
        }
        RoomEvent::TrackMuted { participant, publication } => {
            emitter.emit(Event::TrackMuted(track_info(
                participant.identity().to_string(),
                publication.source(),
                true,
                publication.dimension(),
            )));
        }
        RoomEvent::TrackUnmuted { participant, publication } => {
            emitter.emit(Event::TrackMuted(track_info(
                participant.identity().to_string(),
                publication.source(),
                false,
                publication.dimension(),
            )));
        }
        RoomEvent::TrackSubscribed { track: RemoteTrack::Video(track), publication, participant } => {
            watch_video_track(shared, &participant, &publication, track);
        }
        RoomEvent::TrackUnsubscribed { track: RemoteTrack::Video(_), publication, participant } => {
            forget_watched(shared, &participant.identity().to_string(), &publication.sid());
        }
        RoomEvent::TrackSubscriptionFailed { participant, error, track_sid } => {
            let source = failed_source(&participant, &track_sid);

            emitter.track_error(
                ErrorCode::SubscribeFailed,
                source,
                format!("subscribing to a track of {}: {error}", participant.identity()),
            );
        }
        RoomEvent::TrackSubscribed { track: RemoteTrack::Audio(track), publication, participant } => {
            let identity = participant.identity().to_string();
            let screen = source_of(publication.source()) == Source::ScreenAudio;

            let mut deafened = {
                let mut state = shared.state();

                if let Some(session) = state.session.as_mut() {
                    let audio = RemoteAudio { track: track.clone(), identity: identity.clone(), screen };
                    session.remote_audio.insert(publication.sid().to_string(), audio);
                }

                state.deafened
            };

            apply_volume(shared, &identity, screen, &track);

            // Un-deafening while this applies would be undone by it: apply until what is applied is current.
            if deafened {
                loop {
                    apply_deafen(&track, deafened);

                    let current = shared.state().deafened;
                    if current == deafened {
                        break;
                    }

                    deafened = current;
                }
            }
        }
        RoomEvent::TrackUnsubscribed { track: RemoteTrack::Audio(_), publication, .. } => {
            if let Some(session) = shared.state().session.as_mut() {
                session.remote_audio.remove(publication.sid().as_str());
            }
        }
        RoomEvent::LocalTrackPublished { publication, .. } => {
            emitter.emit(Event::TrackPublished(track_info(
                room.local_participant().identity().to_string(),
                publication.source(),
                publication.is_muted(),
                publication.dimension(),
            )));
        }
        RoomEvent::LocalTrackUnpublished { publication, .. } => {
            let source = source_of(publication.source());

            match source {
                Source::Microphone => forget_microphone(shared, Some(&publication.sid())),
                Source::Camera | Source::Screen => forget_video(shared, source, Some(&publication.sid())),
                Source::ScreenAudio => forget_screen_audio(shared, Some(&publication.sid())),
                _ => {}
            }

            emitter.emit(Event::TrackUnpublished(track_info(
                room.local_participant().identity().to_string(),
                publication.source(),
                publication.is_muted(),
                publication.dimension(),
            )));
        }
        RoomEvent::ActiveSpeakersChanged { speakers } => {
            let identities = speakers.iter().map(|speaker| speaker.identity().to_string()).collect();
            emitter.emit(Event::ActiveSpeakers { identities });
        }
        RoomEvent::ParticipantPermissionChanged { participant: Participant::Local(_), .. } => {
            tokio::spawn(publish_microphone(shared.clone(), generation, room.clone()));
            sync_published(shared, generation, room);
        }
        RoomEvent::Reconnecting => emitter.emit(Event::Reconnecting),
        RoomEvent::Reconnected => {
            emitter.emit(Event::Reconnected);

            for participant in room.remote_participants().into_values() {
                reconcile_participant(shared, &participant);
            }

            sync_published(shared, generation, room);
        }
        RoomEvent::Disconnected { reason } => {
            end_session(shared, generation);
            emitter.emit(Event::Disconnected { reason: reason_name(reason).into() });
            return false;
        }
        _ => {}
    }

    true
}

/// Only the track `sid` names, when given: an unpublish reported late must not end a newer track.
fn forget_microphone(shared: &Shared, sid: Option<&TrackSid>) {
    if let Some(session) = shared.state().session.as_mut() {
        if sid.is_some_and(|sid| session.microphone.as_ref().is_some_and(|microphone| microphone.publication.sid() != *sid)) {
            return;
        }

        if let Some(microphone) = session.microphone.take() {
            microphone.level_task.abort();
        }
    }
}

fn may_publish(room: &Room, source: i32) -> bool {
    let Some(permission) = room.local_participant().permission() else {
        return true;
    };

    permission.can_publish && (permission.can_publish_sources.is_empty() || permission.can_publish_sources.contains(&source))
}

async fn publish_microphone(shared: Arc<Shared>, generation: u64, room: Arc<Room>) {
    if !may_publish(&room, MICROPHONE_SOURCE) {
        return;
    }

    {
        let mut state = shared.state();

        let Some(session) = state.session.as_mut().filter(|session| session.generation == generation)
        else {
            return;
        };

        if session.microphone.is_some() || session.microphone_publishing {
            return;
        }

        session.microphone_publishing = true;
    }

    let result = publish_microphone_track(&shared, &room).await;

    let mut state = shared.state();
    let muted = state.microphone_muted;

    let Some(session) = state.session.as_mut().filter(|session| session.generation == generation)
    else {
        return;
    };

    session.microphone_publishing = false;

    match result {
        Ok((publication, track)) => {
            if muted {
                apply_mute(&publication, true);
            }

            let level_task = tokio::spawn(poll_level(shared.clone(), generation, room.local_participant(), track));
            session.microphone = Some(Microphone { publication, level_task: level_task.abort_handle() });
        }
        Err(message) => {
            drop(state);
            shared.emitter.track_error(ErrorCode::PublishFailed, Source::Microphone, message);
        }
    }
}

async fn publish_microphone_track(
    shared: &Shared,
    room: &Room,
) -> Result<(LocalTrackPublication, LocalAudioTrack), String> {
    let audio = audio::ensure_audio(shared, 0).ok_or("audio devices are unavailable")?;
    let track = LocalAudioTrack::create_audio_track("microphone", audio.rtc_source());

    let options = TrackPublishOptions { source: TrackSource::Microphone, ..Default::default() };

    let publication = room
        .local_participant()
        .publish_track(LocalTrack::Audio(track.clone()), options)
        .await
        .map_err(|error| format!("publishing the microphone: {error}"))?;

    Ok((publication, track))
}

async fn poll_level(shared: Arc<Shared>, generation: u64, participant: LocalParticipant, track: LocalAudioTrack) {
    let mut interval = time::interval(LEVEL_INTERVAL);
    interval.set_missed_tick_behavior(MissedTickBehavior::Skip);

    let mut last = 0.0_f32;

    loop {
        interval.tick().await;

        let level = if track.is_muted() { 0.0 } else { participant.audio_level().clamp(0.0, 1.0) };

        if level == last {
            continue;
        }

        if !is_current(&shared, generation) {
            return;
        }

        last = level;
        shared.emitter.emit(Event::LocalAudioLevel { level });
    }
}

fn failed_source(participant: &RemoteParticipant, sid: &TrackSid) -> Source {
    participant.get_track_publication(sid).map_or(Source::Unknown, |publication| source_of(publication.source()))
}

/// Only the track `sid` names, when given: an unpublish reported late must not end a newer track.
fn forget_video(shared: &Shared, source: Source, sid: Option<&TrackSid>) {
    if let Some(session) = shared.state().session.as_mut() {
        let published = session.published(source);

        if sid.is_some_and(|sid| published.as_ref().is_some_and(|video| video.publication.sid() != *sid)) {
            return;
        }

        if let Some(video) = published.take() {
            video.input.retire();
        }
    }
}

fn wish(state: &State, source: Source) -> Option<LocalOptions> {
    match source {
        Source::Screen => state.screen.map(LocalOptions::Screen),
        _ => state.camera.map(LocalOptions::Camera),
    }
}

fn name_of(source: Source) -> &'static str {
    if source == Source::Screen { "screen" } else { "camera" }
}

fn watch_video_track(
    shared: &Arc<Shared>,
    participant: &RemoteParticipant,
    publication: &RemoteTrackPublication,
    track: RemoteVideoTrack,
) {
    let identity = participant.identity().to_string();
    let source = source_of(publication.source());
    let key = (identity.clone(), source);

    let wish = {
        let mut state = shared.state();
        let wish = state.watches.get(&key).copied();

        if wish.is_some() && shared.video.is_connected() {
            if let Some(session) = state.session.as_mut() {
                let task = video::spawn_stream(shared.clone(), identity, source, track);
                let watched = WatchedVideo { sid: publication.sid(), task };

                if let Some(previous) = session.remote_video.insert(key, watched) {
                    previous.task.abort();
                }
            }
        }

        wish
    };

    match wish {
        Some(quality) => publication.set_video_quality(quality_of(quality)),
        None => publication.set_subscribed(false),
    }
}

fn forget_watched(shared: &Shared, identity: &str, sid: &TrackSid) {
    let mut state = shared.state();

    let Some(session) = state.session.as_mut() else { return };

    session.remote_video.retain(|key, watched| {
        let gone = key.0 == identity && watched.sid == *sid;

        if gone {
            watched.task.abort();
        }

        !gone
    });
}

async fn sync_video(shared: Arc<Shared>, generation: u64, room: Arc<Room>, source: Source) {
    {
        let mut state = shared.state();

        let Some(session) = state.session.as_mut().filter(|session| session.generation == generation) else {
            return;
        };

        if *session.busy(source) {
            return;
        }

        *session.busy(source) = true;
    }

    loop {
        let (wish, current) = {
            let mut state = shared.state();
            let wish = wish(&state, source);

            let Some(session) = state.session.as_mut().filter(|session| session.generation == generation) else {
                return;
            };

            let current = session.published(source).as_ref().map(|video| (video.options, video.publication.sid()));
            (wish, current)
        };

        match (wish, current) {
            (None, None) => break,
            (Some(wanted), Some((options, _))) if wanted == options => break,
            (Some(LocalOptions::Screen(wanted)), Some((LocalOptions::Screen(_), _))) if retune_screen(&shared, generation, wanted) => break,
            (_, Some((_, sid))) => {
                forget_video(&shared, source, None);
                let _ = room.local_participant().unpublish_track(&sid).await;
            }
            (Some(wanted), None) => {
                let permitted = if source == Source::Screen { SCREEN_SOURCE } else { CAMERA_SOURCE };

                if !may_publish(&room, permitted) {
                    shared.emitter.track_error(
                        ErrorCode::PermissionDenied,
                        source,
                        format!("the token does not allow publishing the {}", name_of(source)),
                    );
                    break;
                }

                if !publish_video(&shared, generation, &room, wanted).await {
                    break;
                }
            }
        }
    }

    if let Some(session) = shared.state().session.as_mut().filter(|session| session.generation == generation) {
        *session.busy(source) = false;
    }
}

/// Changes how the published screen is sent without publishing it again. False when that is not
/// possible, and the screen is published anew.
fn retune_screen(shared: &Shared, generation: u64, wanted: ScreenOptions) -> bool {
    let published = {
        let mut state = shared.state();

        state
            .session
            .as_mut()
            .filter(|session| session.generation == generation)
            .and_then(|session| session.screen.as_ref())
            .map(|video| (video.publication.clone(), video.input.clone()))
    };

    let Some((publication, input)) = published else { return false };
    let Some(LocalTrack::Video(track)) = publication.track() else { return false };
    let Some(transceiver) = track.transceiver() else { return false };

    let sender = transceiver.sender();
    let mut parameters = sender.parameters();

    let Some(encoding) = parameters.encodings.first_mut() else { return false };
    encoding.max_bitrate = Some(u64::from(wanted.kbps) * 1000);
    encoding.max_framerate = Some(f64::from(wanted.fps));
    parameters.set_degradation_preference(screen_degradation(wanted));

    if sender.set_parameters(parameters).is_err() {
        return false;
    }

    let options = LocalOptions::Screen(wanted);
    input.set_bounds(&options);

    if let Some(video) = shared
        .state()
        .session
        .as_mut()
        .filter(|session| session.generation == generation)
        .and_then(|session| session.screen.as_mut())
    {
        video.options = options;
    }

    true
}

/// False when publishing failed, or the session ended meanwhile.
async fn publish_video(shared: &Arc<Shared>, generation: u64, room: &Room, options: LocalOptions) -> bool {
    let source = options.source();
    let identity = room.local_participant().identity().to_string();

    let (resolution, screencast, publish_options) = match options {
        LocalOptions::Camera(camera) => (VideoResolution { width: camera.width, height: camera.height }, false, camera_publish_options(camera)),
        LocalOptions::Screen(screen) => {
            let height = screen.max_height.unwrap_or(1080);
            (VideoResolution { width: height * 16 / 9, height }, true, screen_publish_options(screen))
        }
    };

    let native = NativeVideoSource::new(resolution, screencast);
    let input = Arc::new(LocalVideo::new(native.clone(), &options, identity, shared.emitter.clone()));

    // Frames pushed while the track is being published are encoded as soon as it is.
    shared.set_video_input(source, Some(input.clone()));

    let track = LocalVideoTrack::create_video_track(name_of(source), RtcVideoSource::Native(native));
    let result = room.local_participant().publish_track(LocalTrack::Video(track), publish_options).await;

    let stale = {
        let mut state = shared.state();
        let current = state.session.as_mut().filter(|session| session.generation == generation);

        match (&result, current) {
            (Ok(publication), Some(session)) => {
                *session.published(source) = Some(PublishedVideo { publication: publication.clone(), options, input: input.clone() });
                false
            }
            _ => true,
        }
    };

    match result {
        Ok(_) if !stale => true,
        Ok(publication) => {
            input.retire();
            let _ = room.local_participant().unpublish_track(&publication.sid()).await;
            false
        }
        Err(error) => {
            input.retire();
            shared.emitter.track_error(ErrorCode::PublishFailed, source, format!("publishing the {}: {error}", name_of(source)));
            false
        }
    }
}

/// Only the track `sid` names, when given: an unpublish reported late must not end a newer track.
fn forget_screen_audio(shared: &Shared, sid: Option<&TrackSid>) {
    if let Some(session) = shared.state().session.as_mut() {
        if sid.is_some_and(|sid| session.screen_audio.as_ref().is_some_and(|audio| audio.publication.sid() != *sid)) {
            return;
        }

        if session.screen_audio.take().is_some() {
            shared.set_screen_audio_input(None);
        }
    }
}

/// Which applications are heard is up to the capture, and changes without publishing again.
async fn sync_screen_audio(shared: Arc<Shared>, generation: u64, room: Arc<Room>) {
    {
        let mut state = shared.state();

        let Some(session) = state.session.as_mut().filter(|session| session.generation == generation) else {
            return;
        };

        if session.screen_audio_busy {
            return;
        }

        session.screen_audio_busy = true;
    }

    loop {
        let (wish, current) = {
            let mut state = shared.state();
            let wish = state.screen_audio.as_ref().map(|options| options.kbps);

            let Some(session) = state.session.as_mut().filter(|session| session.generation == generation) else {
                return;
            };

            (wish, session.screen_audio.as_ref().map(|audio| (audio.kbps, audio.publication.sid())))
        };

        match (wish, current) {
            (None, None) => break,
            (Some(wanted), Some((kbps, _))) if wanted == kbps => break,
            (_, Some((_, sid))) => {
                forget_screen_audio(&shared, None);
                let _ = room.local_participant().unpublish_track(&sid).await;
            }
            (Some(kbps), None) => {
                if !may_publish(&room, SCREEN_AUDIO_SOURCE) {
                    shared.emitter.track_error(
                        ErrorCode::PermissionDenied,
                        Source::ScreenAudio,
                        "the token does not allow publishing the screen audio",
                    );
                    break;
                }

                if !publish_screen_audio(&shared, generation, &room, kbps).await {
                    break;
                }
            }
        }
    }

    if let Some(session) = shared.state().session.as_mut().filter(|session| session.generation == generation) {
        session.screen_audio_busy = false;
    }
}

/// Stereo, without the processing meant for voices, and never stopped for silence.
async fn publish_screen_audio(shared: &Arc<Shared>, generation: u64, room: &Room, kbps: u32) -> bool {
    let processing = AudioSourceOptions { echo_cancellation: false, noise_suppression: false, auto_gain_control: false };
    let source = NativeAudioSource::new(processing, app_audio::RATE, app_audio::CHANNELS, 0);

    shared.set_screen_audio_input(Some(source.clone()));

    let track = LocalAudioTrack::create_audio_track("screen_audio", RtcAudioSource::Native(source));

    let options = TrackPublishOptions {
        source: TrackSource::ScreenshareAudio,
        audio_encoding: Some(AudioEncoding { max_bitrate: u64::from(kbps) * 1000 }),
        dtx: false,
        ..Default::default()
    };

    let result = room.local_participant().publish_track(LocalTrack::Audio(track), options).await;

    let stale = {
        let mut state = shared.state();
        let current = state.session.as_mut().filter(|session| session.generation == generation);

        match (&result, current) {
            (Ok(publication), Some(session)) => {
                session.screen_audio = Some(ScreenAudio { publication: publication.clone(), kbps });
                false
            }
            _ => true,
        }
    };

    match result {
        Ok(_) if !stale => true,
        Ok(publication) => {
            let _ = room.local_participant().unpublish_track(&publication.sid()).await;
            false
        }
        Err(error) => {
            shared.set_screen_audio_input(None);
            shared.emitter.track_error(ErrorCode::PublishFailed, Source::ScreenAudio, format!("publishing the screen audio: {error}"));
            false
        }
    }
}

/// One layer at the chosen bitrate. Text stays sharp, dropping frames, unless motion is preferred.
fn screen_publish_options(options: ScreenOptions) -> TrackPublishOptions {
    TrackPublishOptions {
        source: TrackSource::Screenshare,
        video_codec: VideoCodec::H264,
        video_encoding: Some(VideoEncoding { max_bitrate: u64::from(options.kbps) * 1000, max_framerate: f64::from(options.fps) }),
        simulcast: false,
        degradation_preference: Some(screen_degradation(options)),
        ..Default::default()
    }
}

fn screen_degradation(options: ScreenOptions) -> DegradationPreference {
    if options.motion { DegradationPreference::MaintainFramerate } else { DegradationPreference::MaintainResolution }
}

/// H.264 is asked for; the SDK publishes VP8 when this host cannot encode it. Three layers from
/// the largest: a quarter and a half of its size, all at the camera's frame rate.
fn camera_publish_options(options: CameraOptions) -> TrackPublishOptions {
    let fps = f64::from(options.fps);

    let layer = |divisor: u32| {
        let width = (options.width / divisor).max(2);
        let height = (options.height / divisor).max(2);

        let mut encoding = options::compute_appropriate_encoding(false, width, height, VideoCodec::H264);
        encoding.max_framerate = fps;

        VideoPreset { width, height, encoding }
    };

    let mut encoding = options::compute_appropriate_encoding(false, options.width, options.height, VideoCodec::H264);
    encoding.max_framerate = fps;

    TrackPublishOptions {
        source: TrackSource::Camera,
        video_codec: VideoCodec::H264,
        video_encoding: Some(VideoEncoding { max_bitrate: encoding.max_bitrate, max_framerate: fps }),
        simulcast: true,
        simulcast_layers: Some(vec![layer(4), layer(2)]),
        ..Default::default()
    }
}

fn source_of(source: TrackSource) -> Source {
    match source {
        TrackSource::Microphone => Source::Microphone,
        TrackSource::Camera => Source::Camera,
        TrackSource::Screenshare => Source::Screen,
        TrackSource::ScreenshareAudio => Source::ScreenAudio,
        TrackSource::Unknown => Source::Unknown,
    }
}

fn reason_name(reason: DisconnectReason) -> &'static str {
    match reason {
        DisconnectReason::ClientInitiated => "client",
        DisconnectReason::DuplicateIdentity => "duplicate_identity",
        DisconnectReason::ServerShutdown => "server_shutdown",
        DisconnectReason::ParticipantRemoved => "participant_removed",
        DisconnectReason::RoomDeleted => "room_deleted",
        DisconnectReason::StateMismatch => "state_mismatch",
        DisconnectReason::JoinFailure => "join_failure",
        DisconnectReason::Migration => "migration",
        DisconnectReason::SignalClose => "signal_closed",
        DisconnectReason::RoomClosed => "room_closed",
        DisconnectReason::ConnectionTimeout => "connection_timeout",
        DisconnectReason::MediaFailure => "media_failure",
        _ => "unknown",
    }
}
