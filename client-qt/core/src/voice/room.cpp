// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice/room.hpp"

#include "net/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <utility>

namespace binguschat::core::detail::voice {

// The browser's RTCIceCandidateInit, which LiveKit exchanges as JSON.
struct IceCandidate {
    std::string candidate;
    std::optional<std::string> sdpMid;
    std::optional<std::int32_t> sdpMLineIndex;
};

namespace {

    using namespace std::chrono_literals;

    constexpr std::chrono::seconds JOIN_TIMEOUT = 15s;
    constexpr std::chrono::seconds ANSWER_TIMEOUT = 10s;
    constexpr std::chrono::seconds PUBLISH_TIMEOUT = 10s;
    constexpr std::chrono::seconds RECOVERY_GRACE = 10s;

    // As many as the SDK offers to start with; the server asks for more when it needs them.
    constexpr std::uint32_t INITIAL_RECEIVERS = 3;
    constexpr std::uint32_t MAX_RECEIVERS = 256;

    constexpr std::size_t MAX_PARTICIPANTS = 2000;

    // What a camera or screen without a size is taken to have.
    constexpr std::uint32_t CAMERA_WIDTH = 1280;
    constexpr std::uint32_t CAMERA_HEIGHT = 720;
    constexpr std::uint32_t SCREEN_HEIGHT = 1080;

    std::int64_t unix_ms()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    }

    // Why the server says it removed us, in the codes the coordinator knows.
    std::string leave_reason(std::int32_t reason)
    {
        switch (reason) {
        case 2:
            return "duplicate_identity";
        case 3:
            return "server_shutdown";
        case 4:
            return "participant_removed";
        case 5:
            return "room_deleted";
        default:
            return "connection_lost";
        }
    }

    std::optional<VideoSource> video_source(const livekit::TrackInfo& track)
    {
        if (track.type != livekit::TrackType::VIDEO) {
            return std::nullopt;
        }

        if (track.source == livekit::TrackSource::CAMERA) {
            return VideoSource::CAMERA;
        }

        if (track.source == livekit::TrackSource::SCREEN_SHARE) {
            return VideoSource::SCREEN;
        }

        return std::nullopt;
    }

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
        constexpr std::array<const char*, 4> NAMES { "microphone", "camera", "screen", "screen-audio" };
        return NAMES[which];
    }

} // namespace

Room::Room(media::MediaEngine& media, RoomConfig config, net::SocketSink sink)
    : media_ { &media }
    , config_ { std::move(config) }
    , muted_ { config_.muted }
    , join_by_ { Clock::now() + JOIN_TIMEOUT }
{
    net::WebSocketConfig socket { .url = livekit::join_url(config_.url), .token = std::move(config_.token) };
    socket_ = std::make_unique<net::WebSocket>("voice socket", std::move(socket), std::move(sink));
}

Room::~Room()
{
    media_->close();
}

std::vector<Event> Room::take_events()
{
    return std::exchange(events_, { });
}

void Room::socket_event(net::SocketEvent&& event)
{
    if (ended_) {
        return;
    }

    if (auto* closed = std::get_if<net::SocketClosed>(&event)) {
        socket_closed(*closed);
        return;
    }

    auto& frame = std::get<net::SocketFrame>(event);
    auto message = frame.binary ? livekit::decode(frame.text) : std::nullopt;

    if (!message) {
        return;
    }

    if (joined_) {
        pong_by_ = Clock::now() + ping_timeout_;
    } else if (!std::holds_alternative<livekit::Join>(*message) && !std::holds_alternative<livekit::Leave>(*message)) {
        return;
    }

    std::visit([this](auto&& content) { handle(std::move(content)); }, std::move(*message));
}

void Room::socket_closed(const net::SocketClosed& closed)
{
    if (!joined_ && closed.refused) {
        int status = closed.refused->status;

        if (status == 401 || status == 403) {
            events_.push_back(Error { "join_unauthorized", "the voice server refused the token" });
            end("join_unauthorized");
            return;
        }

        if (status == 404) {
            events_.push_back(Error { "join_unsupported", "the voice server is too old for this client" });
            end("join_unsupported");
            return;
        }
    }

    end(joined_ ? "connection_lost" : "connect_failed");
}

void Room::end(std::string reason)
{
    if (ended_) {
        return;
    }

    ended_ = true;
    events_.push_back(Disconnected { std::move(reason) });
}

void Room::leave()
{
    if (joined_ && !ended_) {
        send(livekit::encode_leave());
    }

    ended_ = true;
}

void Room::send(std::string message)
{
    socket_->send(std::move(message));
}

void Room::handle(livekit::Join&& join)
{
    if (joined_) {
        return;
    }

    joined_ = true;
    sid_ = std::move(join.participant.sid);
    identity_ = std::move(join.participant.identity);
    version_ = join.participant.version;
    permission_ = std::move(join.participant.permission);

    ping_interval_ = std::chrono::seconds { join.ping_interval > 0 ? std::min(join.ping_interval, 60) : 5 };
    ping_timeout_ = std::chrono::seconds { join.ping_timeout > 0 ? std::clamp(join.ping_timeout, 5, 120) : 15 };
    next_ping_ = Clock::now() + ping_interval_;
    pong_by_ = Clock::now() + ping_timeout_;

    media_->open(config_.connection, join.ice_servers, join.relay_only);
    apply_mute();
    receivers_ = 2 * INITIAL_RECEIVERS;
    media_->add_receivers(INITIAL_RECEIVERS, INITIAL_RECEIVERS);

    for (auto& participant : join.others) {
        update_participant(std::move(participant));
    }

    negotiate();
    sync_local(MICROPHONE);
    sync_local(CAMERA);
    sync_local(SCREEN);
    sync_local(SCREEN_AUDIO);
}

void Room::negotiate()
{
    if (offering_) {
        renegotiate_ = true;
        return;
    }

    offering_ = true;
    renegotiate_ = false;
    answer_by_ = Clock::now() + ANSWER_TIMEOUT;
    media_->create_offer();
}

void Room::handle(livekit::Answer&& answer)
{
    // An ID of 0 is a server that does not number them.
    if (!offering_ || offer_id_ == 0 || (answer.id != 0 && answer.id != offer_id_)) {
        return;
    }

    media_->set_answer(answer.sdp);

    // Negotiating again may turn every layer back on.
    for (Local which : { CAMERA, SCREEN }) {
        apply_layers(local_[which]);
    }

    offering_ = false;
    answer_by_.reset();

    if (renegotiate_) {
        negotiate();
    }
}

void Room::handle(livekit::Trickle&& trickle)
{
    auto candidate = net::parse_json<IceCandidate>(trickle.candidate_init);

    if (!candidate || candidate->candidate.empty()) {
        return;
    }

    media_->add_candidate(candidate->sdpMid.value_or(""), candidate->sdpMLineIndex.value_or(0), candidate->candidate);
}

void Room::handle(livekit::MediaSections&& sections)
{
    std::uint32_t audio = std::min(sections.audios, MAX_RECEIVERS - receivers_);
    std::uint32_t video = std::min(sections.videos, MAX_RECEIVERS - receivers_ - audio);

    if (audio > 0 || video > 0) {
        receivers_ += audio + video;
        media_->add_receivers(audio, video);
    }

    // With receivers to spare the server asks for none, and only waits for a new offer.
    negotiate();
}

void Room::handle(livekit::ParticipantUpdate&& update)
{
    for (auto& participant : update.participants) {
        update_participant(std::move(participant));
    }
}

void Room::update_participant(livekit::ParticipantInfo&& info)
{
    if (info.sid == sid_ || info.identity == identity_) {
        if (info.sid == sid_ && info.version >= version_) {
            version_ = info.version;
            update_permission(info.permission);
        }

        return;
    }

    if (info.identity.empty() || info.sid.empty()) {
        return;
    }

    auto found = participants_.find(info.identity);
    bool same = found != participants_.end() && found->second.sid == info.sid;

    if (same && info.version < found->second.version) {
        return;
    }

    if (info.disconnected) {
        if (same) {
            remove_participant(info.identity);
        }

        return;
    }

    // The same identity joined again.
    if (found != participants_.end() && !same) {
        remove_participant(info.identity);
    }

    if (!participants_.contains(info.identity) && participants_.size() >= MAX_PARTICIPANTS) {
        return;
    }

    Participant& participant = participants_[info.identity];
    participant.sid = info.sid;
    participant.version = info.version;
    update_tracks(info.identity, participant, std::move(info.tracks));

    for (const auto& [track, audio] : audio_tracks_) {
        if (audio.participant_sid == participant.sid) {
            apply_volume(track, audio);
        }
    }
}

void Room::update_tracks(const std::string& identity, Participant& participant, std::vector<livekit::TrackInfo>&& tracks)
{
    for (const auto& old : participant.tracks) {
        if (std::ranges::contains(tracks, old.sid, &livekit::TrackInfo::sid)) {
            continue;
        }

        subscribed_.erase(old.sid);

        std::erase_if(videos_, [&](const auto& entry) {
            if (entry.second.track_sid != old.sid) {
                return false;
            }

            events_.push_back(VideoStreamEnded { entry.first });
            return true;
        });

        if (auto source = video_source(old)) {
            events_.push_back(TrackUnpublished { identity, *source });
        }
    }

    for (const auto& track : tracks) {
        auto old = std::ranges::find(participant.tracks, track.sid, &livekit::TrackInfo::sid);
        bool added = old == participant.tracks.end();

        if (added && track.type == livekit::TrackType::AUDIO && track.source != livekit::TrackSource::SCREEN_SHARE_AUDIO) {
            send(livekit::encode_subscribe(participant.sid, track.sid, true));
        }

        if (added || old->muted != track.muted || old->width != track.width || old->height != track.height) {
            announce(identity, track);
        }
    }

    participant.tracks = std::move(tracks);
    sync_subscriptions(identity, participant);
    bind_videos();
}

// Reports a video track, at the size it arrives at once that is known.
void Room::announce(const std::string& identity, const livekit::TrackInfo& track)
{
    auto source = video_source(track);

    if (!source) {
        return;
    }

    TrackPublished published { identity, *source, track.muted, track.width, track.height };

    for (const auto& [id, video] : videos_) {
        if (video.track_sid == track.sid && video.width != 0) {
            published.width = video.width;
            published.height = video.height;
        }
    }

    events_.push_back(std::move(published));
}

void Room::sync_subscriptions(const std::string& identity, const Participant& participant)
{
    for (const auto& track : participant.tracks) {
        // A screen's sound comes and goes with watching the screen.
        if (track.type == livekit::TrackType::AUDIO && track.source == livekit::TrackSource::SCREEN_SHARE_AUDIO) {
            bool watched = watches_.contains({ identity, VideoSource::SCREEN });

            if (watched != subscribed_.contains(track.sid)) {
                send(livekit::encode_subscribe(participant.sid, track.sid, watched));

                if (watched) {
                    subscribed_[track.sid] = VideoQuality::HIGH;
                } else {
                    subscribed_.erase(track.sid);
                }
            }

            continue;
        }

        auto source = video_source(track);

        if (!source) {
            continue;
        }

        auto wanted = watches_.find({ identity, *source });
        auto sent = subscribed_.find(track.sid);

        if (wanted == watches_.end()) {
            if (sent != subscribed_.end()) {
                send(livekit::encode_subscribe(participant.sid, track.sid, false));
                subscribed_.erase(sent);
            }

            continue;
        }

        if (sent == subscribed_.end()) {
            send(livekit::encode_subscribe(participant.sid, track.sid, true));
        } else if (sent->second == wanted->second) {
            continue;
        }

        send(livekit::encode_track_quality(track.sid, static_cast<std::uint32_t>(wanted->second)));
        subscribed_[track.sid] = wanted->second;
    }
}

void Room::watch(const std::string& identity, VideoSource source, std::optional<VideoQuality> quality)
{
    if (quality) {
        watches_[{ identity, source }] = *quality;
    } else {
        watches_.erase({ identity, source });
    }

    auto found = participants_.find(identity);

    if (!ended_ && found != participants_.end()) {
        sync_subscriptions(identity, found->second);
    }
}

// Names the engine's video tracks whose publisher is now known.
void Room::bind_videos()
{
    for (auto& [track, video] : videos_) {
        if (video.bound) {
            continue;
        }

        for (const auto& [identity, participant] : participants_) {
            if (participant.sid != video.participant_sid) {
                continue;
            }

            auto info = std::ranges::find(participant.tracks, video.track_sid, &livekit::TrackInfo::sid);

            if (info == participant.tracks.end()) {
                continue;
            }

            if (auto source = video_source(*info)) {
                video.bound = true;
                events_.push_back(VideoStream { track, identity, *source });

                if (video.width != 0) {
                    announce(identity, *info);
                }
            }
        }
    }
}

void Room::video_size(const media::VideoSize& size)
{
    if (!videos_.contains(size.track) && videos_.size() >= MAX_RECEIVERS) {
        return;
    }

    RemoteVideo& video = videos_[size.track];
    video.width = size.width;
    video.height = size.height;

    if (!video.bound) {
        return;
    }

    for (const auto& [identity, participant] : participants_) {
        auto info = std::ranges::find(participant.tracks, video.track_sid, &livekit::TrackInfo::sid);

        if (participant.sid == video.participant_sid && info != participant.tracks.end()) {
            announce(identity, *info);
        }
    }
}

void Room::remove_participant(const std::string& identity)
{
    auto found = participants_.find(identity);

    if (found == participants_.end()) {
        return;
    }

    update_tracks(identity, found->second, { });
    speaking_.erase(found->second.sid);
    participants_.erase(found);
}

void Room::update_permission(const std::optional<livekit::Permission>& permission)
{
    if (!permission) {
        return;
    }

    permission_ = permission;
    sync_local(MICROPHONE);
    sync_local(CAMERA);
    sync_local(SCREEN);
    sync_local(SCREEN_AUDIO);
}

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

        if (plan.layers.size() == plan_video(source, *previous).layers.size()) {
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

    constexpr std::array<livekit::TrackSource, 4> SOURCES { livekit::TrackSource::MICROPHONE, livekit::TrackSource::CAMERA,
        livekit::TrackSource::SCREEN_SHARE, livekit::TrackSource::SCREEN_SHARE_AUDIO };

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

    auto source = which == CAMERA ? VideoSource::CAMERA : VideoSource::SCREEN;
    auto plan = plan_video(source, *track.options);

    track.watched = (1U << plan.layers.size()) - 1;

    send(livekit::encode_add_video(track.cid, which == CAMERA ? livekit::TrackSource::CAMERA : livekit::TrackSource::SCREEN_SHARE, plan.width,
        plan.height, plan.layers));
}

void Room::unpublish(Local which)
{
    LocalTrack& track = local_[which];

    if (track.state == LocalTrack::State::PUBLISHED) {
        media_->remove_track(track.cid);
        negotiate();

        if (which == MICROPHONE) {
            report_level(0);
        } else if (which != SCREEN_AUDIO) {
            events_.push_back(LocalVideo { which == CAMERA ? VideoSource::CAMERA : VideoSource::SCREEN, false });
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
    events_.push_back(Error { std::move(code), std::move(message), which == CAMERA ? VideoSource::CAMERA : VideoSource::SCREEN });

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

void Room::handle(livekit::TrackPublished&& published)
{
    for (Local which : { MICROPHONE, CAMERA, SCREEN, SCREEN_AUDIO }) {
        LocalTrack& track = local_[which];

        if (track.state != LocalTrack::State::PUBLISHING || published.cid != track.cid) {
            continue;
        }

        track.state = LocalTrack::State::PUBLISHED;
        track.sid = std::move(published.track.sid);
        track.publish_by.reset();

        if (which == MICROPHONE) {
            media_->add_microphone(track.cid);
            negotiate();

            // Muted or unmuted while the server was answering.
            if (published.track.muted != effective_mute()) {
                send(livekit::encode_mute(track.sid, effective_mute()));
            }
        } else if (which == SCREEN_AUDIO) {
            media_->add_screen_audio(track.cid, *track.kbps);
            negotiate();
        } else {
            auto source = which == CAMERA ? VideoSource::CAMERA : VideoSource::SCREEN;

            media_->add_video(source, track.cid, plan_video(source, *track.options).settings);
            negotiate();
            events_.push_back(LocalVideo { source, true });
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

    for (Local which : { MICROPHONE, CAMERA, SCREEN, SCREEN_AUDIO }) {
        if (local_[which].state == LocalTrack::State::PUBLISHING && response.cid == local_[which].cid) {
            refuse(which, "publish_failed", std::format("the server refused the {}: {}", local_name(which), response.message));
        }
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

        auto source = which == CAMERA ? VideoSource::CAMERA : VideoSource::SCREEN;
        std::size_t count = plan_video(source, *track.options).layers.size();
        std::uint32_t watched = qualities.enabled & ((1U << count) - 1);

        // Only qualities above the layers there are: the largest serves them.
        if (watched == 0 && qualities.enabled != 0) {
            watched = 1U << (count - 1);
        }

        if (watched != track.watched) {
            track.watched = watched;
            apply_layers(track);
        }
    }
}

void Room::handle(livekit::SubscriptionError&& error)
{
    if (subscribed_.erase(error.sid) > 0) {
        events_.push_back(Error { "subscribe_failed", std::format("a track could not be received (error {})", error.error) });
    }
}

bool Room::effective_mute() const noexcept
{
    return muted_ || server_muted_;
}

void Room::apply_mute()
{
    media_->set_muted(effective_mute());
}

void Room::set_muted(bool muted)
{
    bool was_muted = effective_mute();

    if (muted != muted_) {
        muted_ = muted;
        server_muted_ = false;
    }

    if (ended_) {
        return;
    }

    apply_mute();

    if (effective_mute() != was_muted && !local_[MICROPHONE].sid.empty()) {
        send(livekit::encode_mute(local_[MICROPHONE].sid, effective_mute()));
    }

    if (effective_mute()) {
        report_level(0);
    }
}

void Room::handle(livekit::Mute&& mute)
{
    for (Local which : { CAMERA, SCREEN }) {
        LocalTrack& video = local_[which];

        if (!video.sid.empty() && mute.sid == video.sid) {
            video.server_muted = mute.muted;
            apply_layers(video);
            send(livekit::encode_mute(video.sid, mute.muted));
        }
    }

    const std::string& microphone = local_[MICROPHONE].sid;

    if (microphone.empty() || mute.sid != microphone) {
        return;
    }

    server_muted_ = mute.muted;
    apply_mute();
    send(livekit::encode_mute(microphone, effective_mute()));

    if (effective_mute()) {
        report_level(0);
    }
}

void Room::report_level(float level)
{
    events_.push_back(Level { level });
}

void Room::handle(livekit::Speakers&& update)
{
    for (const auto& speaker : update.speakers) {
        if (speaker.sid == sid_) {
            report_level(effective_mute() ? 0 : speaker.level);
        }

        if (!speaker.active) {
            speaking_.erase(speaker.sid);
        } else if (speaking_.size() < MAX_PARTICIPANTS || speaking_.contains(speaker.sid)) {
            speaking_[speaker.sid] = speaker.level;
        }
    }

    std::vector<std::pair<float, std::string>> active;

    for (const auto& [sid, level] : speaking_) {
        if (sid == sid_) {
            active.emplace_back(level, identity_);
            continue;
        }

        for (const auto& [identity, participant] : participants_) {
            if (participant.sid == sid) {
                active.emplace_back(level, identity);
            }
        }
    }

    std::ranges::sort(active);

    Speakers speakers;

    for (auto& [level, identity] : active) {
        speakers.identities.push_back(std::move(identity));
    }

    events_.push_back(std::move(speakers));
}

void Room::handle(livekit::Leave&& leave)
{
    end(leave.disconnect ? leave_reason(leave.reason) : "connection_lost");
}

void Room::handle(livekit::Pong&& pong)
{
    std::int64_t now = unix_ms();

    if (pong.last_ping_timestamp > 0 && pong.last_ping_timestamp <= now) {
        rtt_ms_ = now - pong.last_ping_timestamp;
    }
}

void Room::media_event(media::Event&& event)
{
    if (ended_ || event.connection != config_.connection) {
        return;
    }

    if (auto* offer = std::get_if<media::Offer>(&event.data)) {
        if (offering_) {
            send(livekit::encode_offer(offer->sdp, ++offer_id_));
        }
    } else if (auto* local = std::get_if<media::Candidate>(&event.data)) {
        IceCandidate candidate { .candidate = std::move(local->candidate), .sdpMid = std::move(local->mid), .sdpMLineIndex = local->line };

        send(livekit::encode_trickle(net::to_json(candidate)));
    } else if (auto* state = std::get_if<media::ConnectionState>(&event.data)) {
        connection_state(*state);
    } else if (auto* added = std::get_if<media::TrackAdded>(&event.data)) {
        // LiveKit names a forwarded track's stream "participant sid|track sid".
        auto separator = added->stream.find('|');

        if (separator == std::string::npos) {
            return;
        }

        std::string owner = added->stream.substr(0, separator);

        std::string sid = added->stream.substr(separator + 1);

        if (sid.empty()) {
            sid = added->track;
        }

        if (added->audio) {
            RemoteAudio& audio = audio_tracks_[added->track];

            audio = { std::move(owner), std::move(sid) };
            apply_volume(added->track, audio);
        } else if (videos_.contains(added->track) || videos_.size() < MAX_RECEIVERS) {
            RemoteVideo& video = videos_[added->track];

            video.participant_sid = std::move(owner);
            video.track_sid = std::move(sid);
            video.bound = false;
            bind_videos();
        }
    } else if (auto* removed = std::get_if<media::TrackRemoved>(&event.data)) {
        audio_tracks_.erase(removed->track);

        if (videos_.erase(removed->track) > 0) {
            events_.push_back(VideoStreamEnded { std::move(removed->track) });
        }
    } else if (auto* size = std::get_if<media::VideoSize>(&event.data)) {
        video_size(*size);
    } else if (auto* error = std::get_if<media::Error>(&event.data)) {
        if (error->code == "negotiation_failed") {
            end("connection_lost");
        } else {
            events_.push_back(Error { std::move(error->code), std::move(error->message) });
        }
    }
}

void Room::connection_state(media::ConnectionState state)
{
    switch (state) {
    case media::ConnectionState::CONNECTED:
        if (!connected_) {
            connected_ = true;
            join_by_.reset();
            events_.push_back(Connected { });
        } else if (recover_by_) {
            recover_by_.reset();
            events_.push_back(Reconnected { });
        }

        break;
    case media::ConnectionState::INTERRUPTED:
        if (connected_ && !recover_by_) {
            recover_by_ = Clock::now() + RECOVERY_GRACE;
            events_.push_back(Reconnecting { });
        }

        break;
    case media::ConnectionState::FAILED:
        end(connected_ ? "connection_lost" : "connect_failed");
        break;
    }
}

void Room::apply_volume(const std::string& track, const RemoteAudio& audio)
{
    for (const auto& [identity, participant] : participants_) {
        auto info = std::ranges::find(participant.tracks, audio.track_sid, &livekit::TrackInfo::sid);

        if (participant.sid == audio.participant_sid && info != participant.tracks.end()) {
            bool screen = info->source == livekit::TrackSource::SCREEN_SHARE_AUDIO;
            media_->set_track_volume(track, screen ? config_.screen_volume(identity) : config_.volume(identity));
        }
    }
}

void Room::apply_volumes()
{
    for (const auto& [track, audio] : audio_tracks_) {
        apply_volume(track, audio);
    }
}

std::optional<Deadline> Room::next_deadline() const
{
    std::optional<Deadline> earliest;

    for (const auto& deadline : { join_by_, next_ping_, pong_by_, answer_by_, recover_by_, local_[MICROPHONE].publish_by,
             local_[CAMERA].publish_by, local_[SCREEN].publish_by, local_[SCREEN_AUDIO].publish_by }) {
        if (!ended_ && deadline && (!earliest || *deadline < *earliest)) {
            earliest = deadline;
        }
    }

    return earliest;
}

void Room::on_deadline(Deadline now)
{
    auto due = [now](const std::optional<Deadline>& deadline) { return deadline && now >= *deadline; };

    if (ended_) {
        return;
    }

    if (due(join_by_)) {
        end("connect_failed");
        return;
    }

    if (due(pong_by_) || due(answer_by_) || due(recover_by_)) {
        end("connection_lost");
        return;
    }

    for (Local which : { MICROPHONE, CAMERA, SCREEN, SCREEN_AUDIO }) {
        if (due(local_[which].publish_by)) {
            refuse(which, "publish_failed", std::format("the server did not answer about the {}", local_name(which)));
        }
    }

    if (due(next_ping_)) {
        next_ping_ = now + ping_interval_;
        send(livekit::encode_ping(unix_ms(), rtt_ms_));
    }
}

} // namespace binguschat::core::detail::voice
