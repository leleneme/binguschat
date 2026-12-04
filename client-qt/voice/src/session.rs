// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

use std::collections::HashMap;
use std::sync::Arc;
use std::time::Duration;

use livekit::options::TrackPublishOptions;
use livekit::prelude::*;
use livekit::DisconnectReason;
use tokio::runtime::Handle;
use tokio::task::AbortHandle;
use tokio::time::{self, MissedTickBehavior};

use crate::audio;
use crate::engine::Shared;
use crate::event::{ErrorCode, Event, Source};

// livekit.TrackSource.MICROPHONE in the permission's list of publishable sources.
const MICROPHONE_SOURCE: i32 = 2;
const LEVEL_INTERVAL: Duration = Duration::from_millis(100);

struct Microphone {
    publication: LocalTrackPublication,
    level_task: AbortHandle,
}

pub struct Session {
    generation: u64,
    task: AbortHandle,
    room: Option<Arc<Room>>,
    microphone: Option<Microphone>,
    microphone_publishing: bool,
    remote_audio: HashMap<String, RemoteAudioTrack>,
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
        }
    }

    /// Stops the session's tasks and hands back the room, if one was joined, to be closed.
    pub fn into_room(self) -> Option<Arc<Room>> {
        self.task.abort();

        if let Some(microphone) = &self.microphone {
            microphone.level_task.abort();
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
            Some(session) => session.remote_audio.values().cloned().collect(),
            None => Vec::new(),
        }
    };

    for track in tracks {
        apply_deafen(&track, deafened);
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

    let connected = Room::connect(&url, &token, RoomOptions::default()).await;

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
    }

    tokio::spawn(publish_microphone(shared.clone(), generation, room.clone()));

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
        shared.emitter.emit(Event::TrackPublished {
            identity: identity.clone(),
            source: source_of(publication.source()),
        });
    }
}

/// Returns false once the session is over.
fn handle_event(shared: &Arc<Shared>, generation: u64, room: &Arc<Room>, event: RoomEvent) -> bool {
    let emitter = &shared.emitter;

    match event {
        RoomEvent::ParticipantConnected(participant) => {
            emitter.emit(Event::ParticipantJoined { identity: participant.identity().to_string() });
        }
        RoomEvent::ParticipantDisconnected(participant) => {
            emitter.emit(Event::ParticipantLeft { identity: participant.identity().to_string() });
        }
        RoomEvent::TrackPublished { publication, participant } => {
            emitter.emit(Event::TrackPublished {
                identity: participant.identity().to_string(),
                source: source_of(publication.source()),
            });
        }
        RoomEvent::TrackUnpublished { publication, participant } => {
            emitter.emit(Event::TrackUnpublished {
                identity: participant.identity().to_string(),
                source: source_of(publication.source()),
            });
        }
        RoomEvent::TrackSubscribed { track: RemoteTrack::Audio(track), publication, .. } => {
            let mut deafened = {
                let mut state = shared.state();

                if let Some(session) = state.session.as_mut() {
                    session.remote_audio.insert(publication.sid().to_string(), track.clone());
                }

                state.deafened
            };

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
            emitter.emit(Event::TrackPublished {
                identity: room.local_participant().identity().to_string(),
                source: source_of(publication.source()),
            });
        }
        RoomEvent::LocalTrackUnpublished { publication, .. } => {
            let source = source_of(publication.source());

            if source == Source::Microphone {
                forget_microphone(shared);
            }

            emitter.emit(Event::TrackUnpublished {
                identity: room.local_participant().identity().to_string(),
                source,
            });
        }
        RoomEvent::ActiveSpeakersChanged { speakers } => {
            let identities = speakers.iter().map(|speaker| speaker.identity().to_string()).collect();
            emitter.emit(Event::ActiveSpeakers { identities });
        }
        RoomEvent::ParticipantPermissionChanged { participant: Participant::Local(_), .. } => {
            tokio::spawn(publish_microphone(shared.clone(), generation, room.clone()));
        }
        RoomEvent::Reconnecting => emitter.emit(Event::Reconnecting),
        RoomEvent::Reconnected => emitter.emit(Event::Reconnected),
        RoomEvent::Disconnected { reason } => {
            end_session(shared, generation);
            emitter.emit(Event::Disconnected { reason: reason_name(reason).into() });
            return false;
        }
        _ => {}
    }

    true
}

fn forget_microphone(shared: &Shared) {
    if let Some(session) = shared.state().session.as_mut() {
        if let Some(microphone) = session.microphone.take() {
            microphone.level_task.abort();
        }
    }
}

fn may_publish_microphone(room: &Room) -> bool {
    let Some(permission) = room.local_participant().permission() else {
        return true;
    };

    permission.can_publish
        && (permission.can_publish_sources.is_empty()
            || permission.can_publish_sources.contains(&MICROPHONE_SOURCE))
}

async fn publish_microphone(shared: Arc<Shared>, generation: u64, room: Arc<Room>) {
    if !may_publish_microphone(&room) {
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
            shared.emitter.error(ErrorCode::PublishFailed, message);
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
