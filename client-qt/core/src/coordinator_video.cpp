// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

// Video in the call (voice client spec §5): the camera the user wants, the tracks others publish, and
// which of them are watched. Frames do not pass here; see VideoHub.

#include "coordinator.hpp"

#include "validation.hpp"

#include <algorithm>
#include <ranges>
#include <utility>

namespace binguschat::core::detail {

namespace {

    bool same_track(const VideoTrack& track, const std::string& member_id, VideoSource source)
    {
        return track.member_id == member_id && track.source == source;
    }

} // namespace

std::string Coordinator::voice_self_id() const
{
    auto state = voice_ ? states_.find(voice_->origin) : states_.end();

    return state == states_.end() ? std::string { } : state->second->self.id;
}

void Coordinator::set_local_video(VideoSource source, LocalVideoState state)
{
    if (!voice_) {
        return;
    }

    LocalVideoState& current = source == VideoSource::SCREEN ? voice_->local_screen : voice_->local_video;

    if (current != state) {
        current = state;
        outbox_->push(LocalVideoChanged { source, state });
    }
}

void Coordinator::send_screen()
{
    const SetScreen& screen = *voice_->screen;
    engine_->set_screen(true, screen.max_height, screen.fps, screen.kbps, screen.motion);
    engine_->set_screen_audio(screen.audio, screen.all_apps, screen.apps, screen.audio_kbps);
}

void Coordinator::stop_screen()
{
    engine_->set_screen(false, 0, 0, 0, false);
    engine_->set_screen_audio(false, false, { }, 0);
}

void Coordinator::publish_video_tracks()
{
    outbox_->push(VideoTracksChanged { voice_->origin, voice_->channel_id, voice_->video_tracks });
}

void Coordinator::handle_set_camera(SetCamera&& command)
{
    if (!voice_) {
        if (command.enabled) {
            outbox_->push(VoiceFailed { command.request, "not_in_call", "there is no call to share the camera in" });
        }

        return;
    }

    if (!command.enabled) {
        voice_->camera.reset();
        set_local_video(VideoSource::CAMERA, LocalVideoState::OFF);
        engine_->set_camera(false, 0, 0, 0);
        return;
    }

    auto state = states_.find(voice_->origin);

    if (state != states_.end()) {
        auto channel = std::ranges::find(state->second->channels, voice_->channel_id, &Channel::id);

        if (channel != state->second->channels.end() && !channel->permissions.video) {
            outbox_->push(VoiceFailed { command.request, "missing_permission", "you cannot use video in this channel" });
            return;
        }
    }

    voice_->camera = command;
    set_local_video(VideoSource::CAMERA, LocalVideoState::STARTING);

    if (voice_->phase == VoiceCall::Phase::CONNECTED || voice_->phase == VoiceCall::Phase::RECONNECTING) {
        engine_->set_camera(true, command.width, command.height, command.fps);
    }
}

void Coordinator::handle_set_screen(SetScreen&& command)
{
    if (!voice_) {
        if (command.enabled) {
            outbox_->push(VoiceFailed { command.request, "not_in_call", "there is no call to share the screen in" });
        }

        return;
    }

    if (!command.enabled) {
        voice_->screen.reset();
        set_local_video(VideoSource::SCREEN, LocalVideoState::OFF);
        stop_screen();
        return;
    }

    auto state = states_.find(voice_->origin);

    if (state != states_.end()) {
        auto channel = std::ranges::find(state->second->channels, voice_->channel_id, &Channel::id);

        if (channel != state->second->channels.end() && !channel->permissions.stream) {
            outbox_->push(VoiceFailed { command.request, "missing_permission", "you cannot share your screen in this channel" });
            return;
        }
    }

    voice_->screen = command;
    set_local_video(VideoSource::SCREEN, LocalVideoState::STARTING);

    if (voice_->phase == VoiceCall::Phase::CONNECTED || voice_->phase == VoiceCall::Phase::RECONNECTING) {
        send_screen();
    }
}

void Coordinator::send_watch(const VideoKey& key, VideoWatch& watch)
{
    auto highest = std::ranges::max(watch.views | std::views::values);

    if (watch.sent != highest) {
        watch.sent = highest;
        engine_->watch(key.member_id, key.source, highest);
    }
}

void Coordinator::handle_watch_video(WatchVideo&& command)
{
    if (!voice_) {
        outbox_->push(VoiceFailed { command.request, "not_in_call", "there is no call to watch video in" });
        return;
    }

    if (!is_uuid(command.member_id)) {
        outbox_->push(VoiceFailed { command.request, "invalid_input", "not a valid ID" });
        return;
    }

    VideoKey key { std::move(command.member_id), command.source };
    auto existing = voice_->watches.find(key);

    if (existing == voice_->watches.end() && voice_->watches.size() >= MAX_WATCHED_VIDEOS) {
        outbox_->push(VoiceFailed { command.request, "too_many_videos", "too many videos are being watched" });
        return;
    }

    bool added = existing == voice_->watches.end();
    VideoWatch& watch = voice_->watches[key];
    watch.views[command.view] = command.quality;

    if (voice_->phase == VoiceCall::Phase::CONNECTED || voice_->phase == VoiceCall::Phase::RECONNECTING) {
        send_watch(key, watch);
    }

    if (!added) {
        return;
    }

    auto track = std::ranges::find_if(voice_->video_tracks, [&](const VideoTrack& other) { return same_track(other, key.member_id, key.source); });

    if (track != voice_->video_tracks.end()) {
        track->watched = true;
        publish_video_tracks();
    }
}

void Coordinator::handle_unwatch_video(UnwatchVideo&& command)
{
    if (!voice_) {
        return;
    }

    VideoKey key { std::move(command.member_id), command.source };
    auto watch = voice_->watches.find(key);

    if (watch == voice_->watches.end() || watch->second.views.erase(command.view) == 0) {
        return;
    }

    if (!watch->second.views.empty()) {
        if (watch->second.sent) {
            send_watch(key, watch->second);
        }

        return;
    }

    if (watch->second.sent) {
        engine_->unwatch(key.member_id, key.source);
    }

    voice_->watches.erase(watch);

    auto track = std::ranges::find_if(voice_->video_tracks, [&](const VideoTrack& other) { return same_track(other, key.member_id, key.source); });

    if (track != voice_->video_tracks.end()) {
        track->watched = false;
        publish_video_tracks();
    }
}

void Coordinator::start_video()
{
    // The engine announces the room's tracks again.
    if (!voice_->video_tracks.empty()) {
        voice_->video_tracks.clear();
        publish_video_tracks();
    }

    for (auto& [key, watch] : voice_->watches) {
        watch.sent.reset();
        send_watch(key, watch);
    }

    if (voice_->camera) {
        set_local_video(VideoSource::CAMERA, LocalVideoState::STARTING);
        engine_->set_camera(true, voice_->camera->width, voice_->camera->height, voice_->camera->fps);
    }

    if (voice_->screen) {
        set_local_video(VideoSource::SCREEN, LocalVideoState::STARTING);
        send_screen();
    }
}

void Coordinator::finish_video(VoiceCall& call)
{
    if (call.camera && engine_) {
        engine_->set_camera(false, 0, 0, 0);
    }

    if (call.screen && engine_) {
        stop_screen();
    }

    if (call.watching_apps && engine_) {
        engine_->watch_shareable_apps(false);
    }

    if (call.local_video != LocalVideoState::OFF) {
        outbox_->push(LocalVideoChanged { VideoSource::CAMERA, LocalVideoState::OFF });
    }

    if (call.local_screen != LocalVideoState::OFF) {
        outbox_->push(LocalVideoChanged { VideoSource::SCREEN, LocalVideoState::OFF });
    }

    if (!call.video_tracks.empty()) {
        outbox_->push(VideoTracksChanged { call.origin, call.channel_id, { } });
    }
}

void Coordinator::video_track_published(voice::TrackPublished&& track)
{
    if (!voice_) {
        return;
    }

    if (track.identity == voice_self_id()) {
        if (track.source == VideoSource::CAMERA && voice_->camera) {
            set_local_video(VideoSource::CAMERA, LocalVideoState::LIVE);
        } else if (track.source == VideoSource::SCREEN && voice_->screen) {
            set_local_video(VideoSource::SCREEN, LocalVideoState::LIVE);
        }

        return;
    }

    VideoTrack published {
        .member_id = std::move(track.identity),
        .source = track.source,
        .width = track.width,
        .height = track.height,
        .muted = track.muted,
        .watched = false,
    };

    published.watched = voice_->watches.contains(VideoKey { published.member_id, published.source });

    auto existing = std::ranges::find_if(voice_->video_tracks, [&](const VideoTrack& other) { return same_track(other, published.member_id, published.source); });

    if (existing != voice_->video_tracks.end()) {
        *existing = std::move(published);
    } else {
        voice_->video_tracks.push_back(std::move(published));
    }

    publish_video_tracks();
}

void Coordinator::video_track_unpublished(const voice::TrackUnpublished& track)
{
    if (!voice_) {
        return;
    }

    if (track.identity == voice_self_id()) {
        if (track.source == VideoSource::CAMERA) {
            set_local_video(VideoSource::CAMERA, voice_->camera ? LocalVideoState::STARTING : LocalVideoState::OFF);
        } else if (track.source == VideoSource::SCREEN) {
            set_local_video(VideoSource::SCREEN, voice_->screen ? LocalVideoState::STARTING : LocalVideoState::OFF);
        }

        return;
    }

    if (std::erase_if(voice_->video_tracks, [&](const VideoTrack& other) { return same_track(other, track.identity, track.source); }) > 0) {
        publish_video_tracks();
    }
}

void Coordinator::video_track_muted(const voice::TrackMuted& track)
{
    if (!voice_) {
        return;
    }

    auto found = std::ranges::find_if(voice_->video_tracks, [&](const VideoTrack& other) { return same_track(other, track.identity, track.source); });

    if (found != voice_->video_tracks.end() && found->muted != track.muted) {
        found->muted = track.muted;
        publish_video_tracks();
    }
}

void Coordinator::video_track_resized(const voice::TrackResized& track)
{
    if (!voice_) {
        return;
    }

    auto found = std::ranges::find_if(voice_->video_tracks, [&](const VideoTrack& other) { return same_track(other, track.identity, track.source); });

    if (found != voice_->video_tracks.end() && (found->width != track.width || found->height != track.height)) {
        found->width = track.width;
        found->height = track.height;
        publish_video_tracks();
    }
}

std::optional<RequestId> Coordinator::video_error(const voice::Error& error)
{
    bool stopped = error.code == "missing_permission" || error.code == "publish_failed";

    if (!stopped || !voice_) {
        return std::nullopt;
    }

    if (error.source == VideoSource::CAMERA && voice_->camera) {
        RequestId request = voice_->camera->request;
        voice_->camera.reset();
        engine_->set_camera(false, 0, 0, 0);
        set_local_video(VideoSource::CAMERA, LocalVideoState::OFF);
        return request;
    }

    if (error.source == VideoSource::SCREEN && voice_->screen) {
        RequestId request = voice_->screen->request;
        voice_->screen.reset();
        stop_screen();
        set_local_video(VideoSource::SCREEN, LocalVideoState::OFF);
        return request;
    }

    return std::nullopt;
}

bool Coordinator::screen_audio_error(voice::Error& error)
{
    if (!error.screen_audio) {
        return false;
    }

    if (voice_ && voice_->screen && voice_->screen->audio) {
        voice_->screen->audio = false;
        engine_->set_screen_audio(false, false, { }, 0);
        outbox_->push(VoiceFailed { voice_->screen->request, "screen_audio_failed", std::move(error.message) });
    }

    return true;
}

void Coordinator::handle_watch_shareable_apps(WatchShareableApps&& command)
{
    if (!voice_ || !engine_) {
        if (command.watching) {
            outbox_->push(ShareableAppsChanged { });
        }

        return;
    }

    voice_->watching_apps = command.watching;
    engine_->watch_shareable_apps(command.watching);
}

} // namespace binguschat::core::detail
