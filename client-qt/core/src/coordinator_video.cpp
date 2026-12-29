// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include <algorithm>
#include <utility>

namespace binguschat::core::detail {

namespace {

    bool same_track(const VideoTrack& track, const std::string& member_id, VideoSource source)
    {
        return track.member_id == member_id && track.source == source;
    }

} // namespace

void Coordinator::publish_video_tracks()
{
    outbox_->push(VideoTracksChanged { voice_->origin, voice_->channel_id, voice_->video_tracks });
}

void Coordinator::handle_set_camera(SetCamera&& command)
{
    if (command.enabled) {
        outbox_->push(VoiceFailed { command.request, "voice_unsupported", "the camera is not available in this build yet" });
    }
}

void Coordinator::handle_set_screen(SetScreen&& command)
{
    if (command.enabled) {
        outbox_->push(VoiceFailed { command.request, "voice_unsupported", "screen sharing is not available in this build yet" });
    }
}

void Coordinator::handle_watch_video(WatchVideo&& command)
{
    outbox_->push(VoiceFailed { command.request, "not_available", "watching video is not available in this build yet" });
}

void Coordinator::handle_watch_shareable_apps(WatchShareableApps&& command)
{
    if (command.watching) {
        outbox_->push(ShareableAppsChanged { });
    }
}

void Coordinator::video_track_published(voice::TrackPublished&& track)
{
    if (!voice_) {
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

    if (std::erase_if(voice_->video_tracks, [&](const VideoTrack& other) { return same_track(other, track.identity, track.source); }) > 0) {
        publish_video_tracks();
    }
}

} // namespace binguschat::core::detail
