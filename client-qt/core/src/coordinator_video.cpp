// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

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

    bool valid_options(const VideoOptions& options)
    {
        constexpr std::uint32_t MAX_DIMENSION = 16384;
        constexpr std::uint32_t MAX_FPS = 120;
        constexpr std::uint32_t MAX_KBPS = 100'000;

        return options.width <= MAX_DIMENSION && options.height <= MAX_DIMENSION && options.fps > 0 && options.fps <= MAX_FPS
            && options.kbps <= MAX_KBPS;
    }

    bool valid_audio(const ScreenAudio& audio)
    {
        constexpr std::uint32_t MIN_KBPS = 6;
        constexpr std::uint32_t MAX_KBPS = 510;

        return audio.kbps >= MIN_KBPS && audio.kbps <= MAX_KBPS;
    }

} // namespace

void Coordinator::publish_video_tracks()
{
    outbox_->push(VideoTracksChanged { voice_->origin, voice_->channel_id, voice_->video_tracks });
}

void Coordinator::set_local_video(VideoSource source, LocalVideoState state)
{
    LocalVideoState& current = voice_->own(source).state;

    if (current != state) {
        current = state;
        outbox_->push(LocalVideoChanged { source, state });
    }
}

void Coordinator::handle_set_video(SetVideo&& command)
{
    bool screen = command.source == VideoSource::SCREEN;

    if (!voice_) {
        if (command.video) {
            outbox_->push(VoiceFailed {
                command.request, "not_in_call", screen ? "there is no call to share the screen in" : "there is no call to share the camera in" });
        }

        return;
    }

    OwnVideo& own = voice_->own(command.source);

    if (!command.video) {
        own.wanted.reset();
        set_local_video(command.source, LocalVideoState::OFF);

        if (screen) {
            voice_->screen_audio.reset();
        }
    } else {
        if (!valid_options(*command.video)) {
            outbox_->push(VoiceFailed { command.request, "invalid_input", "not a valid size, frame rate or bitrate" });
            return;
        }

        if (screen && command.audio && !valid_audio(*command.audio)) {
            outbox_->push(VoiceFailed { command.request, "invalid_input", "not a valid sound bitrate" });
            return;
        }

        if (auto state = states_.find(voice_->origin); state != states_.end()) {
            auto channel = std::ranges::find(state->second->channels, voice_->channel_id, &Channel::id);

            if (channel != state->second->channels.end() && !(screen ? channel->permissions.stream : channel->permissions.video)) {
                outbox_->push(VoiceFailed { command.request, "missing_permission",
                    screen ? "you cannot share your screen in this channel" : "you cannot use video in this channel" });
                return;
            }
        }

        own.wanted = command.video;
        own.request = command.request;

        if (own.state == LocalVideoState::OFF) {
            set_local_video(command.source, LocalVideoState::STARTING);
        }

        if (screen) {
            voice_->screen_audio = std::move(command.audio);
        }
    }

    // Before the room hears of the sound: without the capture it is not published.
    if (screen && !sync_app_audio()) {
        stop_screen_audio("the applications' sound cannot be captured");
    }

    if (room_) {
        room_->set_video(command.source, own.wanted);

        if (screen) {
            room_->set_screen_audio(voice_->screen_audio.transform(&ScreenAudio::kbps));
        }

        dispatch_room_events();
    }
}

// Runs the application audio while its list is watched or its sound is shared. False when it was
// needed and could not start.
bool Coordinator::sync_app_audio()
{
    if (!voice_ || (!voice_->watching_apps && !voice_->screen_audio)) {
        app_audio_.reset();
        return true;
    }

    if (!app_audio_) {
        if (!media_) {
            return false;
        }

        std::uint64_t instance = ++app_audio_instance_;
        auto self = *self_;

        // Runs on the audio thread: must never wait for room.
        media::AppAudio::Sinks sinks {
            .apps =
                [self, instance](std::vector<ShareableApp>&& apps) {
                    static_cast<void>(self.reply(CoordinatorMessage { AppAudioReport { instance, std::move(apps) } }));
                },
            .frames = [engine = media_.get()](std::span<const std::int16_t, media::APP_AUDIO_SAMPLES> frame) { static_cast<void>(engine->push_screen_audio(frame.data())); },
            .lost = [self, instance] { static_cast<void>(self.reply(CoordinatorMessage { AppAudioReport { instance, std::nullopt } })); },
        };

        app_audio_ = media::AppAudio::create(std::move(sinks));

        if (!app_audio_) {
            return false;
        }

        app_audio_->watch(voice_->watching_apps);
    }

    app_audio_->capture(voice_->screen_audio);
    return true;
}

// The screen goes on without its sound.
void Coordinator::stop_screen_audio(std::string message)
{
    if (!voice_ || !voice_->screen_audio) {
        return;
    }

    voice_->screen_audio.reset();

    if (room_) {
        room_->set_screen_audio(std::nullopt);
        dispatch_room_events();
    }

    if (voice_) {
        static_cast<void>(sync_app_audio());
        outbox_->push(VoiceFailed { voice_->screen.request, "screen_audio_failed", std::move(message) });
    }
}

void Coordinator::handle_app_audio(AppAudioReport&& report)
{
    if (!voice_ || !app_audio_ || report.instance != app_audio_instance_) {
        return;
    }

    bool lost = !report.apps.has_value();

    if (lost) {
        app_audio_.reset();
    }

    if (voice_->watching_apps) {
        outbox_->push(ShareableAppsChanged { lost ? std::vector<ShareableApp> { } : std::move(*report.apps) });
    }

    if (lost) {
        stop_screen_audio("the connection to the audio server was lost");
    }
}

void Coordinator::local_video_changed(const voice::LocalVideo& video)
{
    if (voice_ && voice_->own(video.source).wanted) {
        set_local_video(video.source, video.live ? LocalVideoState::LIVE : LocalVideoState::STARTING);
    }
}

void Coordinator::video_failed(VideoSource source, voice::Error&& error)
{
    if (!voice_) {
        return;
    }

    OwnVideo& own = voice_->own(source);

    if (!own.wanted) {
        return;
    }

    own.wanted.reset();
    set_local_video(source, LocalVideoState::OFF);

    if (source == VideoSource::SCREEN) {
        voice_->screen_audio.reset();
        static_cast<void>(sync_app_audio());
    }

    outbox_->push(VoiceFailed { own.request, std::move(error.code), std::move(error.message) });
}

// What the user wants of video, for a room just opened.
void Coordinator::restore_video()
{
    for (auto source : { VideoSource::CAMERA, VideoSource::SCREEN }) {
        room_->set_video(source, voice_->own(source).wanted);
    }

    room_->set_screen_audio(voice_->screen_audio.transform(&ScreenAudio::kbps));

    for (const auto& [key, views] : voice_->watches) {
        watch_in_room(key);
    }
}

// At the highest quality any view asks for, or not at all.
void Coordinator::watch_in_room(const VideoKey& key)
{
    if (!room_) {
        return;
    }

    std::optional<VideoQuality> quality;

    if (auto found = voice_->watches.find(key); found != voice_->watches.end()) {
        quality = std::ranges::max(found->second | std::views::values);
    }

    room_->watch(key.first, key.second, quality);
    dispatch_room_events();
}

void Coordinator::mark_watched(const VideoKey& key, bool watched)
{
    auto track = std::ranges::find_if(voice_->video_tracks, [&](const VideoTrack& other) { return same_track(other, key.first, key.second); });

    if (track != voice_->video_tracks.end()) {
        track->watched = watched;
        publish_video_tracks();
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
    bool added = !voice_->watches.contains(key);

    if (added && voice_->watches.size() >= MAX_WATCHED_VIDEOS) {
        outbox_->push(VoiceFailed { command.request, "too_many_videos", "too many videos are being watched" });
        return;
    }

    voice_->watches[key][command.view] = command.quality;
    watch_in_room(key);

    if (added && voice_) {
        mark_watched(key, true);
    }
}

void Coordinator::handle_unwatch_video(UnwatchVideo&& command)
{
    if (!voice_) {
        return;
    }

    VideoKey key { std::move(command.member_id), command.source };
    auto watch = voice_->watches.find(key);

    if (watch == voice_->watches.end() || watch->second.erase(command.view) == 0) {
        return;
    }

    bool removed = watch->second.empty();

    if (removed) {
        voice_->watches.erase(watch);
    }

    watch_in_room(key);

    if (removed && voice_) {
        mark_watched(key, false);
    }
}

void Coordinator::handle_watch_shareable_apps(WatchShareableApps&& command)
{
    if (!voice_) {
        if (command.watching) {
            outbox_->push(ShareableAppsChanged { });
        }

        return;
    }

    voice_->watching_apps = command.watching;

    // One just started is already watching.
    bool running = app_audio_ != nullptr;

    if (!sync_app_audio()) {
        if (command.watching) {
            outbox_->push(ShareableAppsChanged { });
        }
    } else if (running && app_audio_) {
        app_audio_->watch(command.watching);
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

    published.watched = voice_->watches.contains({ published.member_id, published.source });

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
