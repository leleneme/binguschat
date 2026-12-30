// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The LiveKit signaling messages and fields the client uses (livekit_rtc.proto, livekit_models.proto).
namespace binguschat::core::detail::livekit {

enum class TrackType {
    AUDIO = 0,
    VIDEO = 1,
    DATA = 2,
};

enum class TrackSource {
    UNKNOWN = 0,
    CAMERA = 1,
    MICROPHONE = 2,
    SCREEN_SHARE = 3,
    SCREEN_SHARE_AUDIO = 4,
};

struct TrackInfo {
    std::string sid;
    TrackType type = TrackType::AUDIO;
    TrackSource source = TrackSource::UNKNOWN;
    bool muted = false;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct Permission {
    bool can_publish = false;

    // Empty for every source.
    std::vector<TrackSource> sources;
};

struct ParticipantInfo {
    std::string sid;
    std::string identity;
    bool disconnected = false;
    std::vector<TrackInfo> tracks;
    std::uint32_t version = 0;
    std::optional<Permission> permission;
};

struct IceServer {
    std::vector<std::string> urls;
    std::string username;
    std::string credential;
};

struct Join {
    ParticipantInfo participant;
    std::vector<ParticipantInfo> others;
    std::vector<IceServer> ice_servers;
    bool relay_only = false;

    // Seconds, 0 when the server did not say.
    std::int32_t ping_timeout = 0;
    std::int32_t ping_interval = 0;
};

struct Answer {
    std::string sdp;
    std::uint32_t id = 0;
};

struct Trickle {
    std::string candidate_init;
};

struct ParticipantUpdate {
    std::vector<ParticipantInfo> participants;
};

struct TrackPublished {
    std::string cid;
    TrackInfo track;
};

struct TrackUnpublished {
    std::string sid;
};

struct Leave {
    std::int32_t reason = 0;

    // Nothing but disconnecting: the server expects no reconnection.
    bool disconnect = true;
};

struct Mute {
    std::string sid;
    bool muted = false;
};

struct Speaker {
    std::string sid;
    float level = 0;
    bool active = false;
};

struct Speakers {
    std::vector<Speaker> speakers;
};

struct Pong {
    std::int64_t last_ping_timestamp = 0;
};

// An AddTrackRequest the server answered; `cid` is empty for other requests.
struct RequestResponse {
    std::int32_t reason = 0;
    std::string cid;
    std::string message;
};

struct MediaSections {
    std::uint32_t audios = 0;
    std::uint32_t videos = 0;
};

// Which qualities of a track of ours somebody watches, one bit per quality.
struct SubscribedQualities {
    std::string sid;
    std::uint32_t enabled = 0;
};

// A subscription that failed.
struct SubscriptionError {
    std::string sid;
    std::int32_t error = 0;
};

// Qualities count from 0, the lowest.
struct VideoLayer {
    std::uint32_t quality = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    // Bits per second.
    std::uint32_t bitrate = 0;
};

// std::monostate is a message the client has no use for.
using ServerMessage = std::variant<std::monostate, Join, Answer, Trickle, ParticipantUpdate, TrackPublished, TrackUnpublished, Leave, Mute, Speakers,
    Pong, RequestResponse, MediaSections, SubscribedQualities, SubscriptionError>;

// Nothing when the message is malformed.
[[nodiscard]] std::optional<ServerMessage> decode(std::string_view data);

[[nodiscard]] std::string encode_offer(std::string_view sdp, std::uint32_t id);
[[nodiscard]] std::string encode_trickle(std::string_view candidate_init);
[[nodiscard]] std::string encode_add_microphone(std::string_view cid, bool muted);
// Stereo, and never stopped for silence.
[[nodiscard]] std::string encode_add_screen_audio(std::string_view cid);
// With more than one layer they are declared as simulcast.
[[nodiscard]] std::string encode_add_video(
    std::string_view cid, TrackSource source, std::uint32_t width, std::uint32_t height, std::span<const VideoLayer> layers);
[[nodiscard]] std::string encode_mute(std::string_view sid, bool muted);
[[nodiscard]] std::string encode_subscribe(std::string_view participant_sid, std::string_view track_sid, bool subscribe);
[[nodiscard]] std::string encode_track_quality(std::string_view track_sid, std::uint32_t quality);
[[nodiscard]] std::string encode_leave();
[[nodiscard]] std::string encode_ping(std::int64_t timestamp_ms, std::int64_t rtt_ms);

// The single-connection signaling URL for a server's ws:// or wss:// address.
[[nodiscard]] std::string join_url(std::string_view server);

} // namespace binguschat::core::detail::livekit
