// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

//! The microphone as the others would get it, outside a call or in one: its level after processing,
//! and optionally played back.
//!
//! webrtc processes the microphone only while something sends it, so the check always sends it
//! through two connections in this process; the receiving one plays it, or is muted.

use std::sync::Arc;
use std::time::Duration;

use livekit::rtc_engine::lk_runtime::LkRuntime;
use livekit::webrtc::RtcError;
use livekit::webrtc::ice_candidate::IceCandidate;
use livekit::webrtc::media_stream_track::MediaStreamTrack;
use livekit::webrtc::peer_connection::{AnswerOptions, OfferOptions, PeerConnection};
use livekit::webrtc::peer_connection_factory::RtcConfiguration;
use livekit::webrtc::peer_connection_factory::native::PeerConnectionFactoryExt;
use tokio::runtime::Handle;
use tokio::sync::mpsc;
use tokio::task::AbortHandle;
use tokio::time::{self, MissedTickBehavior};

use crate::audio;
use crate::engine::Shared;
use crate::event::{ErrorCode, Event};
use crate::processing::{self, MIN_THRESHOLD_DB};

const LEVEL_INTERVAL: Duration = Duration::from_millis(50);

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CheckMode {
    Off,
    Meter,
    Listen,
}

impl CheckMode {
    pub fn from_c(value: i32) -> Option<Self> {
        match value {
            0 => Some(Self::Off),
            1 => Some(Self::Meter),
            2 => Some(Self::Listen),
            _ => None,
        }
    }
}

pub struct RunningCheck {
    poll: AbortHandle,
    _loopback: Loopback,
}

impl Drop for RunningCheck {
    fn drop(&mut self) {
        self.poll.abort();
    }
}

/// Failures answer `request`.
pub fn set(runtime: &Handle, shared: &Arc<Shared>, mode: CheckMode, request: u64) {
    let (generation, previous) = {
        let mut state = shared.state();
        state.check_generation += 1;
        (state.check_generation, state.check.take())
    };

    // Closing the connections calls into webrtc: not under the lock.
    drop(previous);

    if mode != CheckMode::Off {
        runtime.spawn(start(shared.clone(), generation, mode == CheckMode::Listen, request));
    }
}

async fn start(shared: Arc<Shared>, generation: u64, listen: bool, request: u64) {
    let preparing = shared.clone();

    match tokio::task::spawn_blocking(move || audio::prepare(&preparing)).await {
        Ok(Ok(_)) => {}
        Ok(Err(message)) => return shared.emitter.answer_error(request, ErrorCode::AudioUnavailable, message),
        Err(_) => return,
    }

    if shared.state().check_generation != generation {
        return;
    }

    let loopback = match Loopback::start(listen).await {
        Ok(loopback) => loopback,
        Err(error) => {
            let message = format!("checking the microphone: {error}");
            return shared.emitter.answer_error(request, ErrorCode::DeviceFailed, message);
        }
    };

    let poll = tokio::spawn(poll_level(shared.clone(), listen));
    let check = RunningCheck { poll: poll.abort_handle(), _loopback: loopback };

    let mut state = shared.state();

    if state.check_generation == generation {
        state.check = Some(check);
        return;
    }

    drop(state);
    drop(check);
}

async fn poll_level(shared: Arc<Shared>, listen: bool) {
    let mut interval = time::interval(LEVEL_INTERVAL);
    interval.set_missed_tick_behavior(MissedTickBehavior::Skip);

    let mut recording = false;

    loop {
        interval.tick().await;

        let level = processing::take_level();

        // Once the audio flows: webrtc turns echo cancellation on when it starts sending, and it
        // would take the played back microphone for echo and cut it.
        if level.is_some() && !recording {
            recording = true;
            let started = shared.clone();

            tokio::task::spawn_blocking(move || {
                audio::reapply_devices(&started);

                if listen {
                    processing::set_echo_cancellation(false);
                }
            });
        }

        let (level, open) = level.unwrap_or((MIN_THRESHOLD_DB, false));
        shared.emitter.emit(Event::MicrophoneLevel { level, open });
    }
}

struct Loopback {
    sender: PeerConnection,
    receiver: PeerConnection,
    forwarding: Vec<AbortHandle>,
    listen: bool,
}

impl Loopback {
    async fn start(listen: bool) -> Result<Loopback, RtcError> {
        let factory = LkRuntime::instance().pc_factory().clone();

        let mut loopback = Loopback {
            sender: factory.create_peer_connection(RtcConfiguration::default())?,
            receiver: factory.create_peer_connection(RtcConfiguration::default())?,
            forwarding: Vec::new(),
            listen,
        };

        if !listen {
            loopback.receiver.on_track(Some(Box::new(|event| {
                event.track.set_enabled(false);
            })));
        }

        // Candidates wait until both descriptions are set, then go to the other side.
        let to_receiver = candidates(&loopback.sender);
        let to_sender = candidates(&loopback.receiver);

        let track = factory.create_device_audio_track("microphone_check");
        loopback.sender.add_track(MediaStreamTrack::Audio(track), &["microphone_check"])?;

        loopback.negotiate().await?;

        loopback.forwarding.push(forward(to_receiver, loopback.receiver.clone()));
        loopback.forwarding.push(forward(to_sender, loopback.sender.clone()));

        Ok(loopback)
    }

    async fn negotiate(&self) -> Result<(), RtcError> {
        let offer = self.sender.create_offer(OfferOptions::default()).await?;
        self.sender.set_local_description(offer.clone()).await?;
        self.receiver.set_remote_description(offer).await?;

        let answer = self.receiver.create_answer(AnswerOptions::default()).await?;
        self.receiver.set_local_description(answer.clone()).await?;
        self.sender.set_remote_description(answer).await
    }
}

impl Drop for Loopback {
    fn drop(&mut self) {
        for task in &self.forwarding {
            task.abort();
        }

        for connection in [&self.sender, &self.receiver] {
            connection.on_ice_candidate(None);
            connection.on_track(None);
            connection.close();
        }

        if self.listen {
            processing::set_echo_cancellation(true);
        }
    }
}

fn candidates(connection: &PeerConnection) -> mpsc::UnboundedReceiver<IceCandidate> {
    let (sender, receiver) = mpsc::unbounded_channel();

    connection.on_ice_candidate(Some(Box::new(move |candidate| {
        let _ = sender.send(candidate);
    })));

    receiver
}

fn forward(mut candidates: mpsc::UnboundedReceiver<IceCandidate>, to: PeerConnection) -> AbortHandle {
    tokio::spawn(async move {
        while let Some(candidate) = candidates.recv().await {
            let _ = to.add_ice_candidate(candidate).await;
        }
    })
    .abort_handle()
}
