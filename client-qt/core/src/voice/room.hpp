// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "net/web_socket.hpp"
#include "voice/events.hpp"
#include "voice/livekit.hpp"
#include "voice/media_engine.hpp"

#include "binguschat/core/actor.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace binguschat::core::detail::voice {

struct RoomConfig {
    // The LiveKit server's ws:// or wss:// address.
    std::string url;
    std::string token;

    // Tells this room's engine events from an earlier one's.
    std::uint64_t connection = 0;
    bool muted = false;

    // How loud a participant and the sound of their screen play, from 0 to 2.
    std::function<float(std::string_view identity)> volume;
    std::function<float(std::string_view identity)> screen_volume;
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

    // Sends the camera or the screen, changes how it is sent, or stops it.
    void set_video(VideoSource source, std::optional<VideoOptions> options);

    // Sends the screen's sound at this bitrate while the screen is sent; std::nullopt stops it.
    void set_screen_audio(std::optional<std::uint32_t> kbps);

    // Receives a member's camera or screen at this quality, now or once published; std::nullopt stops it.
    void watch(const std::string& identity, VideoSource source, std::optional<VideoQuality> quality);

    // Call when RoomConfig's volumes would answer differently.
    void apply_volumes();

    void leave();

    [[nodiscard]] std::vector<Event> take_events();

private:
    enum Local : std::size_t {
        MICROPHONE,
        CAMERA,
        SCREEN,
        SCREEN_AUDIO,
    };

    struct LocalTrack {
        enum class State {
            NONE,
            PUBLISHING,
            PUBLISHED,
            REFUSED,
        };

        State state = State::NONE;
        std::string cid;
        std::string sid;
        std::optional<Deadline> publish_by;

        // Videos only: what is wanted, how many layers were declared, those somebody watches, and
        // muted by the server.
        std::optional<VideoOptions> options;
        std::size_t layers = 0;
        std::uint32_t watched = 0;
        bool server_muted = false;

        // The screen's sound only: what is wanted.
        std::optional<std::uint32_t> kbps;
    };

    struct RemoteAudio {
        std::string participant_sid;
        std::string track_sid;
    };

    struct RemoteVideo {
        std::string participant_sid;
        std::string track_sid;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        bool bound = false;
    };

    struct Participant {
        std::string sid;
        std::uint32_t version = 0;
        std::vector<livekit::TrackInfo> tracks;
    };

    struct PublishedTrack {
        const std::string& identity;
        const livekit::TrackInfo& info;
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
    void handle(livekit::SubscribedQualities&& qualities);
    void handle(livekit::SubscriptionError&& error);

    void connection_state(media::ConnectionState state);
    void socket_closed(const net::SocketClosed& closed);
    void send(std::string message);
    void negotiate();
    void update_participant(livekit::ParticipantInfo&& info);
    void remove_participant(const std::string& identity);
    void update_tracks(const std::string& identity, Participant& participant, std::vector<livekit::TrackInfo>&& tracks);
    void update_permission(std::optional<livekit::Permission>&& permission);
    void sync_local(Local which);
    void sync_locals();
    [[nodiscard]] std::optional<Local> publishing(std::string_view cid) const;
    void expire_publishing(Deadline now);
    void publish(Local which);
    void unpublish(Local which);
    void refuse(Local which, std::string code, std::string message);
    void apply_layers(const LocalTrack& track);
    void sync_subscriptions(const std::string& identity, const Participant& participant);
    void announce(const std::string& identity, const livekit::TrackInfo& track);
    void bind_videos();
    void remote_track_added(media::TrackAdded&& added);
    void video_size(const media::VideoSize& size);

    // Null at the limit of tracks.
    [[nodiscard]] RemoteVideo* remote_video(const std::string& track);
    [[nodiscard]] const std::pair<const std::string, Participant>* find_participant(std::string_view sid) const;
    [[nodiscard]] std::optional<PublishedTrack> find_track(std::string_view participant_sid, std::string_view track_sid) const;
    [[nodiscard]] bool effective_mute() const noexcept;
    void apply_mute();
    void apply_volume(const std::string& track, const RemoteAudio& audio);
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

    // By the engine's track ID.
    std::unordered_map<std::string, RemoteAudio> audio_tracks_;

    // The levels of who is speaking, by sid.
    std::unordered_map<std::string, float> speaking_;

    // An offer is on its way, and another is needed once it is answered.
    bool offering_ = false;
    bool renegotiate_ = false;
    std::uint32_t offer_id_ = 0;
    std::uint32_t receivers_ = 0;

    std::array<LocalTrack, 4> local_;
    std::uint32_t published_ = 0;

    // What is watched, by identity and source, and the quality asked for each subscribed track, by sid;
    // that of a screen's sound means nothing.
    std::map<std::pair<std::string, VideoSource>, VideoQuality> watches_;
    std::unordered_map<std::string, VideoQuality> subscribed_;

    // By the engine's track ID.
    std::unordered_map<std::string, RemoteVideo> videos_;

    bool muted_ = false;
    bool server_muted_ = false;

    std::chrono::seconds ping_interval_ { 0 };
    std::chrono::seconds ping_timeout_ { 0 };
    std::int64_t rtt_ms_ = 0;

    std::optional<Deadline> join_by_;
    std::optional<Deadline> next_ping_;
    std::optional<Deadline> pong_by_;
    std::optional<Deadline> answer_by_;
    std::optional<Deadline> recover_by_;
};

} // namespace binguschat::core::detail::voice
