// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

// The tracks the client publishes.

#include "voice/room.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace binguschat::core::detail::voice {

namespace {

    using namespace std::chrono_literals;

    constexpr std::chrono::seconds PUBLISH_TIMEOUT = 10s;

    // What a camera or screen without a size is taken to have.
    constexpr std::uint32_t CAMERA_WIDTH = 1280;
    constexpr std::uint32_t CAMERA_HEIGHT = 720;
    constexpr std::uint32_t SCREEN_HEIGHT = 1080;

    // By Room::Local.
    constexpr std::array<livekit::TrackSource, 4> SOURCES { livekit::TrackSource::MICROPHONE, livekit::TrackSource::CAMERA,
        livekit::TrackSource::SCREEN_SHARE, livekit::TrackSource::SCREEN_SHARE_AUDIO };
    constexpr std::array<const char*, 4> NAMES { "microphone", "camera", "screen", "screen-audio" };

    // The LiveKit SDKs' H.264 bitrate for a camera of a size, in kbps: that of the first of their
    // presets wider than it, from the table of the closer aspect.
    std::uint32_t camera_kbps(std::uint32_t width, std::uint32_t height)
    {
        using Preset = std::pair<std::uint32_t, std::uint32_t>;

        constexpr std::array<Preset, 9> WIDE {
            { { 160, 90 }, { 320, 160 }, { 384, 180 }, { 640, 450 }, { 960, 800 }, { 1280, 1700 }, { 1920, 3000 }, { 2560, 5000 }, { 3840, 8000 } }
        };
        constexpr std::array<Preset, 9> NARROW {
            { { 160, 80 }, { 240, 100 }, { 320, 150 }, { 480, 225 }, { 640, 300 }, { 720, 450 }, { 960, 1500 }, { 1440, 2500 }, { 1920, 3500 } }
        };

        std::uint32_t size = std::max(width, height);
        float aspect = static_cast<float>(size) / static_cast<float>(std::min(width, height));
        const auto& presets = std::abs(aspect - 16.0F / 9.0F) < std::abs(aspect - 4.0F / 3.0F) ? WIDE : NARROW;

        auto found = std::ranges::find_if(presets, [size](const Preset& preset) { return preset.first > size; });
        return found != presets.end() ? found->second : presets.back().second;
    }

    // How a video is sent, and what the server is told about its layers.
    struct VideoPlan {
        media::VideoSettings settings;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::vector<livekit::VideoLayer> layers;
    };

    VideoPlan plan_video(VideoSource source, const VideoOptions& options)
    {
        VideoPlan plan;
        plan.settings.fps = options.fps;

        if (source == VideoSource::SCREEN) {
            std::uint32_t height = options.height != 0 ? options.height : SCREEN_HEIGHT;
            std::uint32_t kbps = options.kbps != 0 ? options.kbps : automatic_screen_kbps(height, options.fps);

            plan.settings.max_width = options.width;
            plan.settings.max_height = options.height;
            plan.settings.motion = options.motion;
            plan.settings.layers.push_back({ 1, kbps });
            plan.width = height * 16 / 9;
            plan.height = height;
            plan.layers.push_back({ 0, plan.width, plan.height, kbps * 1000 });
            return plan;
        }

        plan.width = options.width != 0 ? options.width : CAMERA_WIDTH;
        plan.height = options.height != 0 ? options.height : CAMERA_HEIGHT;
        plan.settings.max_width = plan.width;
        plan.settings.max_height = plan.height;
        plan.settings.motion = true;

        std::uint32_t size = std::max(plan.width, plan.height);

        for (std::uint32_t divisor : { 4U, 2U, 1U }) {
            if ((divisor == 4 && size < 960) || (divisor == 2 && size < 480)) {
                continue;
            }

            std::uint32_t width = std::max(plan.width / divisor, 2U);
            std::uint32_t height = std::max(plan.height / divisor, 2U);
            std::uint32_t kbps = camera_kbps(width, height);
            auto quality = static_cast<std::uint32_t>(plan.layers.size());

            plan.settings.layers.push_back({ divisor, kbps });
            plan.layers.push_back({ quality, width, height, kbps * 1000 });
        }

        return plan;
    }

    const char* local_name(std::size_t which)
    {
        return NAMES[which];
    }

    VideoSource video_of(std::size_t which)
    {
        return SOURCES[which] == livekit::TrackSource::CAMERA ? VideoSource::CAMERA : VideoSource::SCREEN;
    }

} // namespace

void Room::set_video(VideoSource source, std::optional<VideoOptions> options)
{
    Local which = source == VideoSource::CAMERA ? CAMERA : SCREEN;
    LocalTrack& track = local_[which];
    auto previous = std::exchange(track.options, options);

    if (options && previous && track.state != LocalTrack::State::NONE) {
        if (*options == *previous) {
            return;
        }

        auto plan = plan_video(source, *options);

        if (plan.layers.size() == track.layers) {
            // Not yet published: the engine gets the new settings when it is.
            if (track.state == LocalTrack::State::PUBLISHED) {
                media_->update_video(track.cid, plan.settings);
                apply_layers(track);
            }

            return;
        }

        unpublish(which);
    }

    sync_local(which);
}

void Room::set_screen_audio(std::optional<std::uint32_t> kbps)
{
    LocalTrack& track = local_[SCREEN_AUDIO];
    auto previous = std::exchange(track.kbps, kbps);

    if (kbps && previous && *kbps != *previous && track.state == LocalTrack::State::PUBLISHED) {
        media_->set_screen_audio_bitrate(track.cid, *kbps);
    }

    sync_local(SCREEN_AUDIO);
}

// Publishes or unpublishes a track, as is wanted and allowed.
void Room::sync_local(Local which)
{
    if (!joined_ || ended_) {
        return;
    }

    LocalTrack& track = local_[which];

    bool wanted = which == MICROPHONE
        || (which == SCREEN_AUDIO ? track.kbps.has_value() && local_[SCREEN].options.has_value() : track.options.has_value());

    if (!wanted) {
        unpublish(which);
        return;
    }

    bool allowed = !permission_
        || (permission_->can_publish && (permission_->sources.empty() || std::ranges::contains(permission_->sources, SOURCES[which])));

    if (!allowed) {
        if (which == MICROPHONE) {
            unpublish(which);
        } else {
            refuse(which, "missing_permission", std::format("the token does not allow publishing the {}", local_name(which)));
        }

        return;
    }

    if (track.state == LocalTrack::State::NONE) {
        publish(which);
    }
}

void Room::sync_locals()
{
    for (Local which : { MICROPHONE, CAMERA, SCREEN, SCREEN_AUDIO }) {
        sync_local(which);
    }
}

void Room::publish(Local which)
{
    LocalTrack& track = local_[which];

    track.state = LocalTrack::State::PUBLISHING;
    track.cid = std::format("{}-{}-{}", local_name(which), config_.connection, ++published_);
    track.publish_by = Clock::now() + PUBLISH_TIMEOUT;
    track.server_muted = false;

    if (which == MICROPHONE) {
        server_muted_ = false;
        apply_mute();
        send(livekit::encode_add_microphone(track.cid, effective_mute()));
        return;
    }

    if (which == SCREEN_AUDIO) {
        send(livekit::encode_add_screen_audio(track.cid));
        return;
    }

    auto plan = plan_video(video_of(which), *track.options);

    track.layers = plan.layers.size();
    track.watched = (1U << track.layers) - 1;

    send(livekit::encode_add_video(track.cid, SOURCES[which], plan.width, plan.height, plan.layers));
}

void Room::unpublish(Local which)
{
    LocalTrack& track = local_[which];

    if (track.state == LocalTrack::State::PUBLISHED) {
        media_->remove_track(track.cid);
        negotiate();

        if (which == CAMERA || which == SCREEN) {
            events_.push_back(LocalVideo { video_of(which), false });
        }
    }

    track.state = LocalTrack::State::NONE;
    track.cid.clear();
    track.sid.clear();
    track.publish_by.reset();
}

// The server will not have the track. A video or its sound is given up; the microphone waits for a
// new permission.
void Room::refuse(Local which, std::string code, std::string message)
{
    if (which == MICROPHONE) {
        local_[which].state = LocalTrack::State::REFUSED;
        local_[which].publish_by.reset();
        events_.push_back(Error { std::move(code), std::move(message) });
        return;
    }

    unpublish(which);

    if (which == SCREEN_AUDIO) {
        local_[which].kbps.reset();
        events_.push_back(Error { .code = std::move(code), .message = std::move(message), .screen_audio = true });
        return;
    }

    local_[which].options.reset();
    events_.push_back(Error { std::move(code), std::move(message), video_of(which) });

    if (which == SCREEN) {
        sync_local(SCREEN_AUDIO);
    }
}

void Room::apply_layers(const LocalTrack& track)
{
    if (track.state == LocalTrack::State::PUBLISHED && track.options) {
        media_->set_video_layers(track.cid, track.server_muted ? 0 : track.watched);
    }
}

std::optional<Room::Local> Room::publishing(std::string_view cid) const
{
    for (Local which : { MICROPHONE, CAMERA, SCREEN, SCREEN_AUDIO }) {
        if (local_[which].state == LocalTrack::State::PUBLISHING && local_[which].cid == cid) {
            return which;
        }
    }

    return std::nullopt;
}

void Room::expire_publishing(Deadline now)
{
    for (Local which : { MICROPHONE, CAMERA, SCREEN, SCREEN_AUDIO }) {
        if (local_[which].publish_by && now >= *local_[which].publish_by) {
            refuse(which, "publish_failed", std::format("the server did not answer about the {}", local_name(which)));
        }
    }
}

void Room::handle(livekit::TrackPublished&& published)
{
    auto which = publishing(published.cid);

    if (!which) {
        return;
    }

    LocalTrack& track = local_[*which];

    track.state = LocalTrack::State::PUBLISHED;
    track.sid = std::move(published.track.sid);
    track.publish_by.reset();

    switch (*which) {
    case MICROPHONE:
        media_->add_microphone(track.cid);
        negotiate();

        // Muted or unmuted while the server was answering.
        if (published.track.muted != effective_mute()) {
            send(livekit::encode_mute(track.sid, effective_mute()));
        }

        break;
    case SCREEN_AUDIO:
        media_->add_screen_audio(track.cid, *track.kbps);
        negotiate();
        break;
    case CAMERA:
    case SCREEN: {
        VideoSource source = video_of(*which);

        media_->add_video(source, track.cid, plan_video(source, *track.options).settings);
        negotiate();
        events_.push_back(LocalVideo { source, true });
        break;
    }
    }
}

void Room::handle(livekit::TrackUnpublished&& unpublished)
{
    for (Local which : { MICROPHONE, CAMERA, SCREEN, SCREEN_AUDIO }) {
        if (local_[which].state == LocalTrack::State::PUBLISHED && unpublished.sid == local_[which].sid) {
            unpublish(which);
        }
    }
}

void Room::handle(livekit::RequestResponse&& response)
{
    // Reasons OK and QUEUED are not refusals.
    if (response.reason == 0 || response.reason == 4) {
        return;
    }

    if (auto which = publishing(response.cid)) {
        refuse(*which, "publish_failed", std::format("the server refused the {}: {}", local_name(*which), response.message));
    }
}

// The server says which qualities of a video of ours anyone watches; none sends nothing.
void Room::handle(livekit::SubscribedQualities&& qualities)
{
    for (Local which : { CAMERA, SCREEN }) {
        LocalTrack& track = local_[which];

        if (track.state != LocalTrack::State::PUBLISHED || qualities.sid != track.sid || !track.options) {
            continue;
        }

        std::uint32_t watched = qualities.enabled & ((1U << track.layers) - 1);

        // Only qualities above the layers there are: the largest serves them.
        if (watched == 0 && qualities.enabled != 0) {
            watched = 1U << (track.layers - 1);
        }

        if (watched != track.watched) {
            track.watched = watched;
            apply_layers(track);
        }
    }
}

} // namespace binguschat::core::detail::voice
