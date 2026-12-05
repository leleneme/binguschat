// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

use std::collections::HashMap;
use std::sync::Arc;
use std::time::Duration;

use livekit::options::{self, TrackPublishOptions, VideoCodec, VideoEncoding, VideoPreset};
use livekit::prelude::*;
use livekit::track::VideoQuality;
use livekit::webrtc::stats::RtcStats;
use livekit::webrtc::video_source::native::NativeVideoSource;
use livekit::webrtc::video_source::{RtcVideoSource, VideoResolution};
use livekit::DisconnectReason;
use tokio::runtime::Handle;
use tokio::task::AbortHandle;
use tokio::time::{self, MissedTickBehavior};

use crate::audio;
use crate::engine::{Quality, Shared, WatchKey};
use crate::event::{ErrorCode, Event, Source, TrackInfo, VideoCodecInfo};
use crate::video::{self, Camera, CameraOptions};

// livekit.TrackSource values in the permission's list of publishable sources.
const CAMERA_SOURCE: i32 = 1;
const MICROPHONE_SOURCE: i32 = 2;
const LEVEL_INTERVAL: Duration = Duration::from_millis(100);
const CODEC_INTERVAL: Duration = Duration::from_secs(3);

struct CameraTrack {
    publication: LocalTrackPublication,
    options: CameraOptions,
    input: Arc<Camera>,
}

struct WatchedVideo {
    sid: TrackSid,
    track: RemoteVideoTrack,
    task: AbortHandle,
}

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
    camera: Option<CameraTrack>,
    camera_busy: bool,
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
            remote_video: HashMap::new(),
        }
    }

    /// Stops the session's tasks and hands back the room, if one was joined, to be closed.
    pub fn into_room(self) -> Option<Arc<Room>> {
        self.task.abort();

        if let Some(microphone) = &self.microphone {
            microphone.level_task.abort();
        }

        if let Some(camera) = &self.camera {
            camera.input.retire();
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
            Some(session) => session.remote_audio.values().cloned().collect(),
            None => Vec::new(),
        }
    };

    for track in tracks {
        apply_deafen(&track, deafened);
    }
}

pub fn set_camera(runtime: &Handle, shared: &Arc<Shared>, options: Option<CameraOptions>) {
    let target = {
        let mut state = shared.state();
        state.camera = options;

        state.session.as_ref().and_then(|session| session.room.clone().map(|room| (session.generation, room)))
    };

    if let Some((generation, room)) = target {
        runtime.spawn(sync_camera(shared.clone(), generation, room));
    }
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

/// Audio is always subscribed to; video only while it is watched.
fn reconcile_participant(shared: &Shared, participant: &RemoteParticipant) {
    for publication in participant.track_publications().into_values() {
        if publication.kind() == TrackKind::Audio && !publication.is_subscribed() {
            publication.set_subscribed(true);
        }
    }

    reconcile_video(shared, participant, None);
}

/// Subscribes to the participant's video tracks that are watched and drops the others, for one
/// source or for all of them.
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
    tokio::spawn(sync_camera(shared.clone(), generation, room.clone()));
    tokio::spawn(poll_codecs(shared.clone(), generation));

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
                Source::Microphone => forget_microphone(shared),
                Source::Camera => forget_camera(shared),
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
            tokio::spawn(sync_camera(shared.clone(), generation, room.clone()));
        }
        RoomEvent::Reconnecting => emitter.emit(Event::Reconnecting),
        RoomEvent::Reconnected => {
            emitter.emit(Event::Reconnected);

            for participant in room.remote_participants().into_values() {
                reconcile_participant(shared, &participant);
            }

            tokio::spawn(sync_camera(shared.clone(), generation, room.clone()));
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

fn forget_microphone(shared: &Shared) {
    if let Some(session) = shared.state().session.as_mut() {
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

fn forget_camera(shared: &Shared) {
    if let Some(session) = shared.state().session.as_mut() {
        if let Some(camera) = session.camera.take() {
            camera.input.retire();
        }
    }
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
                let task = video::spawn_stream(shared.clone(), identity, source, track.clone());
                let watched = WatchedVideo { sid: publication.sid(), track, task };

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

/// Brings the published camera in line with the wish: published with the wanted options, or not at all.
async fn sync_camera(shared: Arc<Shared>, generation: u64, room: Arc<Room>) {
    {
        let mut state = shared.state();

        let Some(session) = state.session.as_mut().filter(|session| session.generation == generation) else {
            return;
        };

        if session.camera_busy {
            return;
        }

        session.camera_busy = true;
    }

    loop {
        let (wish, current) = {
            let state = shared.state();

            let Some(session) = state.session.as_ref().filter(|session| session.generation == generation) else {
                return;
            };

            let current = session.camera.as_ref().map(|camera| (camera.options, camera.publication.sid()));
            (state.camera, current)
        };

        match (wish, current) {
            (None, None) => break,
            (Some(wanted), Some((options, _))) if wanted == options => break,
            (_, Some((_, sid))) => {
                forget_camera(&shared);
                let _ = room.local_participant().unpublish_track(&sid).await;
            }
            (Some(wanted), None) => {
                if !may_publish(&room, CAMERA_SOURCE) {
                    shared.emitter.track_error(
                        ErrorCode::PermissionDenied,
                        Source::Camera,
                        "the token does not allow publishing the camera",
                    );
                    break;
                }

                if !publish_camera(&shared, generation, &room, wanted).await {
                    break;
                }
            }
        }
    }

    if let Some(session) = shared.state().session.as_mut().filter(|session| session.generation == generation) {
        session.camera_busy = false;
    }
}

/// False when publishing failed, or the session ended meanwhile.
async fn publish_camera(shared: &Arc<Shared>, generation: u64, room: &Room, options: CameraOptions) -> bool {
    let identity = room.local_participant().identity().to_string();

    let source = NativeVideoSource::new(VideoResolution { width: options.width, height: options.height }, false);
    let input = Arc::new(Camera::new(source.clone(), options, identity, shared.emitter.clone()));

    // Frames pushed while the track is being published are encoded as soon as it is.
    shared.set_camera_input(Some(input.clone()));

    let track = LocalVideoTrack::create_video_track("camera", RtcVideoSource::Native(source));
    let result = room.local_participant().publish_track(LocalTrack::Video(track), camera_publish_options(options)).await;

    let stale = {
        let mut state = shared.state();
        let current = state.session.as_mut().filter(|session| session.generation == generation);

        match (&result, current) {
            (Ok(publication), Some(session)) => {
                session.camera = Some(CameraTrack { publication: publication.clone(), options, input: input.clone() });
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
            shared.emitter.track_error(ErrorCode::PublishFailed, Source::Camera, format!("publishing the camera: {error}"));
            false
        }
    }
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

type CodecKey = (Option<String>, Source);
type CodecFacts = (String, String, bool);

/// While the camera is published or a track is watched, asks libwebrtc every few seconds which
/// codec and implementation are in use, and says so when that changes.
async fn poll_codecs(shared: Arc<Shared>, generation: u64) {
    let mut interval = time::interval(CODEC_INTERVAL);
    interval.set_missed_tick_behavior(MissedTickBehavior::Skip);

    let mut known: HashMap<CodecKey, CodecFacts> = HashMap::new();

    loop {
        interval.tick().await;

        let (camera, watched) = {
            let state = shared.state();

            let Some(session) = state.session.as_ref().filter(|session| session.generation == generation) else {
                return;
            };

            let camera = session.camera.as_ref().and_then(|camera| camera.publication.track());
            let watched: Vec<(WatchKey, RemoteVideoTrack)> =
                session.remote_video.iter().map(|(key, watched)| (key.clone(), watched.track.clone())).collect();

            (camera, watched)
        };

        let mut current: Vec<CodecKey> = Vec::new();

        if let Some(LocalTrack::Video(track)) = camera {
            let key = (None, Source::Camera);
            current.push(key.clone());

            if let Ok(stats) = track.get_stats().await {
                report_codec(&shared, &mut known, key, encoder_facts(&stats));
            }
        }

        for ((identity, source), track) in watched {
            let key = (Some(identity), source);
            current.push(key.clone());

            if let Ok(stats) = track.get_stats().await {
                report_codec(&shared, &mut known, key, decoder_facts(&stats));
            }
        }

        known.retain(|key, _| current.contains(key));
    }
}

fn report_codec(shared: &Shared, known: &mut HashMap<CodecKey, CodecFacts>, key: CodecKey, facts: Option<CodecFacts>) {
    let Some(facts) = facts else { return };

    if known.get(&key) == Some(&facts) {
        return;
    }

    let (codec, implementation, hardware) = facts.clone();
    known.insert(key.clone(), facts);

    shared.emitter.emit(Event::VideoCodec(VideoCodecInfo { identity: key.0, source: key.1, codec, implementation, hardware }));
}

fn codec_name(stats: &[RtcStats], codec_id: &str) -> Option<String> {
    stats.iter().find_map(|stat| match stat {
        RtcStats::Codec(codec) if codec.rtc.id == codec_id => {
            Some(codec.codec.mime_type.rsplit('/').next().unwrap_or_default().to_ascii_lowercase())
        }
        _ => None,
    })
}

/// The largest layer being encoded.
fn encoder_facts(stats: &[RtcStats]) -> Option<CodecFacts> {
    let outbound = stats
        .iter()
        .filter_map(|stat| match stat {
            RtcStats::OutboundRtp(outbound) if !outbound.outbound.encoder_implementation.is_empty() => Some(outbound),
            _ => None,
        })
        .max_by_key(|outbound| outbound.outbound.frame_width)?;

    let codec = codec_name(stats, &outbound.stream.codec_id)?;
    Some((codec, outbound.outbound.encoder_implementation.clone(), outbound.outbound.power_efficient_encoder))
}

fn decoder_facts(stats: &[RtcStats]) -> Option<CodecFacts> {
    let inbound = stats.iter().find_map(|stat| match stat {
        RtcStats::InboundRtp(inbound) if !inbound.inbound.decoder_implementation.is_empty() => Some(inbound),
        _ => None,
    })?;

    let codec = codec_name(stats, &inbound.stream.codec_id)?;
    Some((codec, inbound.inbound.decoder_implementation.clone(), inbound.inbound.power_efficient_decoder))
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
