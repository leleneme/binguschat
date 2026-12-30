// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice/room.hpp"

#include "net/json.hpp"

#include <algorithm>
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
    constexpr std::chrono::seconds RECOVERY_GRACE = 10s;

    // As many as the SDK offers to start with; the server asks for more when it needs them.
    constexpr std::uint32_t INITIAL_RECEIVERS = 3;
    constexpr std::uint32_t MAX_RECEIVERS = 256;

    constexpr std::size_t MAX_PARTICIPANTS = 2000;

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
    sync_locals();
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
            update_permission(std::move(info.permission));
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

    if (!same) {
        if (found != participants_.end()) {
            remove_participant(info.identity);
        } else if (participants_.size() >= MAX_PARTICIPANTS) {
            return;
        }
    }

    Participant& participant = participants_[info.identity];
    participant.sid = std::move(info.sid);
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
        bool screen_sound = track.type == livekit::TrackType::AUDIO && track.source == livekit::TrackSource::SCREEN_SHARE_AUDIO;
        auto source = screen_sound ? std::optional { VideoSource::SCREEN } : video_source(track);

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

        VideoQuality quality = screen_sound ? VideoQuality::HIGH : wanted->second;

        if (sent == subscribed_.end()) {
            send(livekit::encode_subscribe(participant.sid, track.sid, true));
        } else if (sent->second == quality) {
            continue;
        }

        if (!screen_sound) {
            send(livekit::encode_track_quality(track.sid, static_cast<std::uint32_t>(quality)));
        }

        subscribed_[track.sid] = quality;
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

        auto found = find_track(video.participant_sid, video.track_sid);

        if (!found) {
            continue;
        }

        if (auto source = video_source(found->info)) {
            video.bound = true;
            events_.push_back(VideoStream { track, found->identity, *source });

            if (video.width != 0) {
                announce(found->identity, found->info);
            }
        }
    }
}

Room::RemoteVideo* Room::remote_video(const std::string& track)
{
    if (!videos_.contains(track) && videos_.size() >= MAX_RECEIVERS) {
        return nullptr;
    }

    return &videos_[track];
}

void Room::video_size(const media::VideoSize& size)
{
    RemoteVideo* video = remote_video(size.track);

    if (video == nullptr) {
        return;
    }

    video->width = size.width;
    video->height = size.height;

    if (!video->bound) {
        return;
    }

    if (auto found = find_track(video->participant_sid, video->track_sid)) {
        announce(found->identity, found->info);
    }
}

const std::pair<const std::string, Room::Participant>* Room::find_participant(std::string_view sid) const
{
    auto found = std::ranges::find(participants_, sid, [](const auto& entry) -> const std::string& { return entry.second.sid; });

    return found != participants_.end() ? &*found : nullptr;
}

std::optional<Room::PublishedTrack> Room::find_track(std::string_view participant_sid, std::string_view track_sid) const
{
    const auto* participant = find_participant(participant_sid);

    if (participant == nullptr) {
        return std::nullopt;
    }

    const auto& tracks = participant->second.tracks;
    auto info = std::ranges::find(tracks, track_sid, &livekit::TrackInfo::sid);

    if (info == tracks.end()) {
        return std::nullopt;
    }

    return PublishedTrack { participant->first, *info };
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

void Room::update_permission(std::optional<livekit::Permission>&& permission)
{
    if (!permission) {
        return;
    }

    permission_ = std::move(permission);
    sync_locals();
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
}

void Room::handle(livekit::Speakers&& update)
{
    for (const auto& speaker : update.speakers) {
        if (!speaker.active) {
            speaking_.erase(speaker.sid);
        } else if (speaking_.size() < MAX_PARTICIPANTS || speaking_.contains(speaker.sid)) {
            speaking_[speaker.sid] = speaker.level;
        }
    }

    std::vector<std::pair<float, std::string_view>> active;
    active.reserve(speaking_.size());

    for (const auto& [sid, level] : speaking_) {
        if (sid == sid_) {
            active.emplace_back(level, identity_);
        } else if (const auto* participant = find_participant(sid)) {
            active.emplace_back(level, participant->first);
        }
    }

    std::ranges::sort(active);

    Speakers speakers;
    speakers.identities.reserve(active.size());

    for (const auto& [level, identity] : active) {
        speakers.identities.emplace_back(identity);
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
        remote_track_added(std::move(*added));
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

void Room::remote_track_added(media::TrackAdded&& added)
{
    // LiveKit names a forwarded track's stream "participant sid|track sid".
    auto separator = added.stream.find('|');

    if (separator == std::string::npos) {
        return;
    }

    std::string owner = added.stream.substr(0, separator);
    std::string sid = added.stream.substr(separator + 1);

    if (sid.empty()) {
        sid = added.track;
    }

    if (added.audio) {
        RemoteAudio& audio = audio_tracks_[added.track];

        audio = { std::move(owner), std::move(sid) };
        apply_volume(added.track, audio);
    } else if (RemoteVideo* video = remote_video(added.track)) {
        video->participant_sid = std::move(owner);
        video->track_sid = std::move(sid);
        video->bound = false;
        bind_videos();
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
    if (auto found = find_track(audio.participant_sid, audio.track_sid)) {
        bool screen = found->info.source == livekit::TrackSource::SCREEN_SHARE_AUDIO;
        media_->set_track_volume(track, screen ? config_.screen_volume(found->identity) : config_.volume(found->identity));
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
    if (ended_) {
        return std::nullopt;
    }

    std::optional<Deadline> earliest;

    for (const auto& deadline : { join_by_, next_ping_, pong_by_, answer_by_, recover_by_, local_[MICROPHONE].publish_by,
             local_[CAMERA].publish_by, local_[SCREEN].publish_by, local_[SCREEN_AUDIO].publish_by }) {
        if (deadline && (!earliest || *deadline < *earliest)) {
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

    expire_publishing(now);

    if (due(next_ping_)) {
        next_ping_ = now + ping_interval_;
        send(livekit::encode_ping(unix_ms(), rtt_ms_));
    }
}

} // namespace binguschat::core::detail::voice
