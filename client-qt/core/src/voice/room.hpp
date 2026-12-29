// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "net/web_socket.hpp"
#include "voice/events.hpp"
#include "voice/livekit.hpp"
#include "voice/media_engine.hpp"

#include "binguschat/core/actor.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace binguschat::core::detail::voice {

struct RoomConfig {
    // The LiveKit server's ws:// or wss:// address.
    std::string url;
    std::string token;

    // Tells this room's engine events from an earlier one's.
    std::uint64_t connection = 0;
    bool muted = false;

    // How loud a participant plays, from 0 to 2.
    std::function<float(std::string_view identity)> volume;
};

// One connection to a LiveKit room, on the thread of its owner. The owner passes it what the socket
// and the engine report, calls on_deadline() when next_deadline() is due, and takes its events
// after each call. Once it reports Disconnected it does nothing more.
class Room {
public:
    Room(media::MediaEngine& media, RoomConfig config, net::SocketSink sink);

    // Closes the connection; what was sent before still leaves.
    ~Room();

    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;
    Room(Room&&) = delete;
    Room& operator=(Room&&) = delete;

    void socket_event(net::SocketEvent&& event);
    void media_event(media::Event&& event);

    [[nodiscard]] std::optional<Deadline> next_deadline() const;
    void on_deadline(Deadline now);

    void set_muted(bool muted);

    // Asks for every participant's volume again.
    void apply_volumes();

    void leave();

    [[nodiscard]] std::vector<Event> take_events();

private:
    enum class Microphone {
        NONE,
        PUBLISHING,
        PUBLISHED,
        REFUSED,
    };

    struct Participant {
        std::string sid;
        std::uint32_t version = 0;
        std::vector<livekit::TrackInfo> tracks;
    };

    void handle(std::monostate) { }
    void handle(livekit::Join&& join);
    void handle(livekit::Answer&& answer);
    void handle(livekit::Trickle&& trickle);
    void handle(livekit::ParticipantUpdate&& update);
    void handle(livekit::TrackPublished&& published);
    void handle(livekit::TrackUnpublished&& unpublished);
    void handle(livekit::Leave&& leave);
    void handle(livekit::Mute&& mute);
    void handle(livekit::Speakers&& speakers);
    void handle(livekit::Pong&& pong);
    void handle(livekit::RequestResponse&& response);
    void handle(livekit::MediaSections&& sections);

    void connection_state(media::ConnectionState state);
    void socket_closed(const net::SocketClosed& closed);
    void send(std::string message);
    void negotiate();
    void update_participant(livekit::ParticipantInfo&& info);
    void remove_participant(const std::string& identity);
    void update_tracks(const std::string& identity, Participant& participant, std::vector<livekit::TrackInfo>&& tracks);
    void update_permission(const std::optional<livekit::Permission>& permission);
    void publish_microphone();
    void unpublish_microphone();
    [[nodiscard]] bool effective_mute() const noexcept;
    void apply_mute();
    void apply_volume(const std::string& track, const std::string& participant_sid);
    void report_level(float level);
    void end(std::string reason);

    media::MediaEngine* media_;
    RoomConfig config_;
    std::unique_ptr<net::WebSocket> socket_;
    std::vector<Event> events_;
    bool ended_ = false;

    bool joined_ = false;
    bool connected_ = false;
    std::string sid_;
    std::string identity_;
    std::uint32_t version_ = 0;
    std::optional<livekit::Permission> permission_;

    // Remote participants by identity.
    std::unordered_map<std::string, Participant> participants_;

    // The sid of the participant each remote audio track is from.
    std::unordered_map<std::string, std::string> audio_tracks_;

    // The levels of who is speaking, by sid.
    std::unordered_map<std::string, float> speaking_;

    // An offer is on its way, and another is needed once it is answered.
    bool offering_ = false;
    bool renegotiate_ = false;
    std::uint32_t offer_id_ = 0;
    std::uint32_t receivers_ = 0;

    Microphone microphone_ = Microphone::NONE;
    std::uint32_t published_ = 0;
    std::string cid_;
    std::string microphone_sid_;
    bool muted_ = false;
    bool server_muted_ = false;

    std::chrono::seconds ping_interval_ { 0 };
    std::chrono::seconds ping_timeout_ { 0 };
    std::int64_t rtt_ms_ = 0;

    std::optional<Deadline> join_by_;
    std::optional<Deadline> next_ping_;
    std::optional<Deadline> pong_by_;
    std::optional<Deadline> answer_by_;
    std::optional<Deadline> publish_by_;
    std::optional<Deadline> recover_by_;
};

} // namespace binguschat::core::detail::voice
