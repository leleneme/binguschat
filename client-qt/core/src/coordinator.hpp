// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/actor.hpp"
#include "binguschat/core/core.hpp"
#include "net/api.hpp"
#include "net/web_socket.hpp"
#include "net/http_client.hpp"
#include "net/origin.hpp"
#include "net/protocol.hpp"
#include "debug_log.hpp"
#include "downloads.hpp"
#include "live_list.hpp"
#include "outbox.hpp"
#include "outgoing_queue.hpp"
#include "poll_ranking.hpp"
#include "range_stream.hpp"
#include "storage/storage.hpp"
#include "video_hub.hpp"
#include "voice/app_audio.hpp"
#include "voice/events.hpp"
#include "voice/media_engine.hpp"
#include "voice/room.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

namespace binguschat::core::detail {

struct HttpDone {
    RequestId request;
    net::HttpResult result;
};

// Something happened on an active guild's event socket. `generation` tells reports of a replaced
// socket from the current one's.
struct SocketReport {
    std::string origin;
    std::uint64_t generation = 0;
    net::SocketEvent event;
};

// Something happened on the voice socket of the room numbered `connection`.
struct VoiceSocketReport {
    std::uint64_t connection = 0;
    net::SocketEvent event;
};

struct CachedChannelLoaded {
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
    storage::CachedChannel cached;
};

[[nodiscard]] inline std::vector<std::shared_ptr<const Message>>::iterator find_shown(std::vector<std::shared_ptr<const Message>>& messages, std::string_view id)
{
    return std::ranges::find(messages, id, [](const std::shared_ptr<const Message>& message) -> const std::string& { return message->id; });
}

// From the application audio numbered `instance`. Without apps, it lost the audio server.
struct AppAudioReport {
    std::uint64_t instance = 0;
    std::optional<std::vector<ShareableApp>> apps;
};

// Gives a stream what to read: an attachment of a guild by its ID, or without an origin, a URL on a
// public server.
struct OpenMedia {
    std::shared_ptr<RangeStream> stream;
    std::string origin;
    std::string target;
};

using CoordinatorMessage
    = std::variant<Command, HttpDone, SocketReport, CachedChannelLoaded, VoiceSocketReport, media::Event, AppAudioReport, OpenMedia>;

[[nodiscard]] Failure failure_from_http(const net::HttpError& error);
[[nodiscard]] Failure failure_from(const net::ApiFailure& failure);

[[nodiscard]] std::expected<Message, Failure> to_message(net::guild_api::MessageData&& data);

enum class ManageAnswer {
    NOTHING,
    CREATED,
    BANS,
    INVITES,
    INVITE,
    AUDIT,
};

// Unset when the URL is not one of the ID server's own avatars.
[[nodiscard]] std::optional<std::filesystem::path> avatar_path(const std::filesystem::path& cache_directory, const std::string& issuer,
    const std::string& url);
[[nodiscard]] std::optional<std::filesystem::path> avatar_path(const std::filesystem::path& cache_directory, const Account& account);

[[nodiscard]] bool is_issuer_avatar(const std::string& issuer, const std::string& url);

[[nodiscard]] std::optional<Message> parse_message(const std::string& json);

// Owns all client state and is only touched by its own thread; it never performs I/O. Multi-step
// work runs as flows keyed by a request ID (the command's, or an internal one), each step starting at
// most one HTTP request. Schedules use wall-clock time because server deadlines are wall-clock times.
class Coordinator {
public:
    // An empty wall_clock means the system clock.
    Coordinator(std::shared_ptr<Outbox> outbox, net::HttpClient& http, net::OriginPolicy policy,
        Address<storage::StorageMessage> storage, storage::StoredState restored, std::function<WallTime()> wall_clock,
        std::shared_ptr<VideoHub> video, std::optional<std::filesystem::path> cache_directory = std::nullopt,
        std::shared_ptr<DebugLog> debug = nullptr, bool preload_audio = false, KlipyConfig klipy = { });

    void on_start(Address<CoordinatorMessage> self);
    void handle(CoordinatorMessage&& message);

    // Closes every event socket while the rest of the coordinator still exists.
    void on_stop();

    // Commands still queued at shutdown: settings are saved anyway (storage stops after the
    // coordinator); everything else needs the network or the UI and is dropped.
    void on_unhandled(CoordinatorMessage&& message);

    [[nodiscard]] std::optional<Deadline> next_deadline();
    void on_deadline(Deadline now);

private:
    struct SignInFlow {
        enum class Step {
            LOGIN,
            ME,
        };

        Step step = Step::LOGIN;
        std::string issuer;
        std::string token;
    };

    struct JoinFlow {
        enum class Step {
            DISCOVER,
            AWAIT_CONFIRM,
            DISCOVER_HOP,
            CHALLENGE,
            PROOF,
            SESSION,
        };

        Step step = Step::DISCOVER;

        std::string requested;

        // `requested`, or the one hop the user confirmed.
        std::string canonical;

        std::optional<std::string> invite;
        net::guild_api::Discovery discovery;
    };

    struct UpkeepFlow {
        enum class Step {
            RENEW,
            CHALLENGE,
            PROOF,
            REVALIDATE,
        };

        Step step = Step::RENEW;
        std::string origin;

        // So an answer about an older ID session is told apart.
        std::string id_token = { };
    };

    struct KeepAliveFlow {
        std::string id_token;
    };

    struct LoadFlow {
        enum class Step {
            SNAPSHOT,
            MEMBERS,
        };

        Step step = Step::SNAPSHOT;
        std::string origin;
        std::shared_ptr<GuildState> state;
        int pages = 0;
    };

    struct PollFlow {
        std::string origin;
    };

    struct HistoryFlow {
        enum class Kind {
            LATEST,
            OLDER,
            NEWER,
            AROUND,
        };

        Kind kind = Kind::LATEST;
        std::string origin;
        std::string channel_id;
        std::uint64_t view = 0;

        // A page for an older window generation is dropped.
        std::uint64_t generation = 0;

        // Unset for reloads.
        RequestId reply_to;
    };

    struct SendFlow {
        std::string origin;
        std::string client_message_id;
    };

    struct UploadFlow {
        std::string origin;
        std::string client_message_id;
        std::size_t index = 0;
    };

    struct ThumbnailFlow {
        std::string origin;
        std::string client_message_id;
        std::size_t index = 0;
    };

    struct DownloadFlow {
        std::string origin;
        std::string attachment_id;
        std::optional<std::string> hash;
        bool thumbnail = false;
    };

    struct MessageActionFlow {
        std::string origin;
        std::string channel_id;
        std::string message_id;
        bool deleting = false;
    };

    // `shown` when the open channel already shows it, so a refusal takes it back.
    struct ReactionFlow {
        std::string origin;
        std::string channel_id;
        std::string message_id;
        std::string emoji;
        bool add = true;
        bool shown = false;
    };

    struct ManageFlow {
        std::string origin;
        ManageAnswer answer = ManageAnswer::NOTHING;
        bool reload = false;
    };

    struct LeaveFlow {
        std::string origin;
    };

    struct SearchFlow {
        std::string origin;
    };

    struct PinListFlow {
        std::string origin;
        std::string channel_id;
    };

    struct PinFlow {
        std::string origin;
        std::string channel_id;
        std::string message_id;
        bool pin = true;
    };

    struct AccountFlow {
        enum class Kind {
            PROFILE,
            AVATAR,
            USERNAME,
            EMAIL,
            PASSWORD,
            RECOVERY_CODE,
            SESSIONS,
            REVOKE,
            EVERYWHERE,
            DELETE,
        };

        Kind kind = Kind::PROFILE;

        std::string session_id = { };
        std::string id_token = { };
    };

    struct AvatarFlow {
        std::string url;
    };

    struct MemberAvatarFlow {
        std::string url;
    };

    struct GuildIconFlow {
        std::string origin;
        std::string hash;
    };

    struct GuildEmojiFlow {
        std::string origin;
        std::string hash;
    };

    struct ProfileFlow {
        std::string issuer;
        std::string subject;
    };

    struct VoiceJoinFlow { };

    struct VoiceStatesFlow {
        std::string origin;
    };

    struct VoiceSelfFlow { };

    struct RevokeFlow { };

    struct PresenceReportFlow {
        std::string origin;
        PresenceStatus status = PresenceStatus::ONLINE;
    };

    struct PresencesFlow {
        std::string origin;
    };

    struct TypingFlow { };

    struct GifSearchFlow { };

    struct LinkedImageFlow {
        std::filesystem::path path;
    };

    struct GifFetchFlow {
        std::string url;
    };

    using Flow = std::variant<SignInFlow, JoinFlow, UpkeepFlow, KeepAliveFlow, LoadFlow, PollFlow, HistoryFlow, SendFlow, UploadFlow, ThumbnailFlow,
        DownloadFlow, MessageActionFlow, ReactionFlow, ManageFlow, LeaveFlow, SearchFlow, PinListFlow, PinFlow, AccountFlow, AvatarFlow, RevokeFlow, MemberAvatarFlow, GuildIconFlow, GuildEmojiFlow, ProfileFlow,
        VoiceJoinFlow, VoiceStatesFlow, VoiceSelfFlow, PresenceReportFlow, PresencesFlow, TypingFlow, GifSearchFlow, GifFetchFlow, LinkedImageFlow>;

    // Not persisted: rebuilt at startup.
    struct Upkeep {
        // About day 20 of 30, jittered so clients spread out.
        WallTime revalidate_from;

        WallTime next_attempt;

        std::optional<WallTime> revalidated_at;

        int failures = 0;
        bool in_flight = false;

        // So a guild that keeps an older profile is asked once per version.
        std::int64_t profile_requested = 0;
    };

    struct KeepAlive {
        WallTime next_attempt;
        std::optional<WallTime> refreshed_at;
        int failures = 0;
        bool in_flight = false;
    };

    // Rebuilt at startup; the statistics are persisted with the guild record.
    struct Polling {
        WallTime next_attempt;
        int failures = 0;
        bool in_flight = false;

        // The guild no longer has the events after our cursors.
        bool from_head = false;

        // Half the guild's event retention: no pause may be longer.
        std::optional<std::chrono::milliseconds> max_pause;

        bool answered = false;
    };

    struct Live {
        std::unique_ptr<net::WebSocket> socket;
        std::uint64_t generation = 0;

        bool ready = false;
        std::optional<WallTime> ready_at;

        bool awaiting_state = false;

        WallTime reconnect_at { };
        int failures = 0;

        // When the applied cursor was last saved.
        WallTime saved_at { };

        // Events were skipped while the state reloaded, so open channels reload once the guild is
        // ready.
        bool fresh_state = false;
    };

    struct Window {
        ChannelMessages data;
        bool loading = false;

        // The cache no longer speaks for this channel.
        bool fetched = false;

        // A resync came while a page was loading: reload once it ends.
        bool reload = false;

        bool latest = false;

        // New messages that arrived while the latest page was in flight.
        std::vector<Message> later;

        bool missed = false;

        std::uint64_t generation = 0;
    };

    // A camera or screen of the user's in the call.
    struct OwnVideo {
        // What the user wants; nothing while it is off.
        std::optional<VideoOptions> wanted;
        LocalVideoState state = LocalVideoState::OFF;

        // The command that set it, which failures are reported against.
        RequestId request { };
    };

    using VideoKey = std::pair<std::string, VideoSource>;

    // The quality each view of a watched track asks for.
    using VideoViews = std::map<std::uint64_t, VideoQuality>;

    struct VoiceCall {
        enum class Phase {
            // Waiting for the audio devices to load, before the guild hears of the call.
            PREPARING,
            REQUESTING,
            CONNECTING,
            CONNECTED,
            // The connection is interrupted and may recover.
            RECONNECTING,
        };

        std::string origin;
        std::string channel_id;

        // Failures are reported against it.
        RequestId request;
        Phase phase = Phase::REQUESTING;

        std::optional<RequestId> token_request;

        // The guild will not give a token.
        bool refused = false;

        // The connection was lost and the call is being joined again.
        bool rejoining = false;
        int attempts = 0;
        std::optional<Deadline> lost_at;
        std::optional<Deadline> retry_at;
        std::optional<Deadline> connected_at;

        OwnVideo camera;
        OwnVideo screen;

        // The sound shared with the screen, and whether the applications are listed.
        std::optional<ScreenAudio> screen_audio;
        bool watching_apps = false;

        // In publish order.
        std::vector<VideoTrack> video_tracks;
        std::map<VideoKey, VideoViews> watches;

        OwnVideo& own(VideoSource source) { return source == VideoSource::CAMERA ? camera : screen; }
    };

    struct VoiceSettings {
        std::optional<std::string> input;
        std::optional<std::string> output;
    };

    // A quiet request, which nobody asked for, does not report its failure.
    struct DeviceRequest {
        AudioKind kind = AudioKind::INPUT;
        std::optional<std::string> selecting;
        bool quiet = false;
    };

    using ChannelKey = std::pair<std::string, std::string>;

    struct ViewKey {
        std::string origin;
        std::string channel_id;
        std::uint64_t view = 0;

        auto operator<=>(const ViewKey&) const = default;
    };

    // Issuer origin and account ID.
    using ProfileKey = std::pair<std::string, std::string>;

    struct CachedProfile {
        PublicProfile profile;
        WallTime expires_at;
    };

    void handle_ping(Ping&& ping);
    void handle_sign_in(SignIn&& command);
    void handle_join(JoinGuild&& command);
    void handle_answer(AnswerOriginChange&& answer);
    void handle_setting(SetSetting&& command);
    void handle_refresh(RefreshGuild&& command);
    void handle_refresh_account(RefreshAccount&& command);
    void handle_view(ViewGuild&& command);

    void handle_open_channel(OpenChannel&& command);
    void handle_close_channel(CloseChannel&& command);
    void handle_load_older(LoadOlderMessages&& command);
    void handle_load_newer(LoadNewerMessages&& command);
    void handle_load_around(LoadMessagesAround&& command);
    void handle_send(SendMessage&& command);
    void handle_retry(RetryMessage&& command);
    void handle_discard(DiscardMessage&& command);
    void handle_edit(EditMessage&& command);
    void handle_delete(DeleteMessage&& command);
    void handle_react(ReactToMessage&& command);
    void handle_pin(PinMessage&& command);
    void handle_list_pins(ListPins&& command);
    void handle_draft(SaveDraft&& command);
    void handle_fetch_attachment(FetchAttachment&& command);
    void handle_cached_channel(CachedChannelLoaded&& loaded);
    void handle_http(HttpDone&& done);
    void handle_socket(SocketReport&& report);
    void record_socket(const SocketReport& report);

    void advance(RequestId request, SignInFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, JoinFlow& flow, net::HttpResult&& result);

    void advance(RequestId request, UpkeepFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, KeepAliveFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, LoadFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, PollFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, HistoryFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, SendFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, UploadFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, ThumbnailFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, DownloadFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, MessageActionFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, ReactionFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, PinFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, PinListFlow& flow, net::HttpResult&& result);

    void handle_manage(ManageGuild&& command);
    void advance(RequestId request, ManageFlow& flow, net::HttpResult&& result);
    void handle_leave(LeaveGuild&& command);
    void advance(RequestId request, LeaveFlow& flow, net::HttpResult&& result);

    void handle_join_voice(JoinVoice&& command);
    void handle_leave_voice(LeaveVoice&& command);
    void handle_voice_muted(SetVoiceMuted&& command);
    void handle_voice_deafened(SetVoiceDeafened&& command);
    void handle_screen_volume(SetScreenVolume&& command);
    void handle_member_volume(SetMemberVolume&& command);
    void apply_member_volumes(const std::string& origin);
    void handle_list_devices(ListAudioDevices&& command);
    void handle_select_device(SelectAudioDevice&& command);
    void handle_voice_processing(SetVoiceProcessing&& command);
    void handle_hardware_encoding(const SetHardwareEncoding& command);
    void handle_check_microphone(CheckMicrophone&& command);
    void handle_voice_event(voice::Event&& event);
    void handle_voice_socket(VoiceSocketReport&& report);
    void handle_app_audio(AppAudioReport&& report);
    void handle_media_event(media::Event&& event);
    void dispatch_room_events();
    void open_room(const std::string& url, const std::string& token);
    void retry_voice();
    void clear_voice_activity();
    [[nodiscard]] float member_volume(std::string_view member_id) const;
    void voice_connected();
    void voice_disconnected(const std::string& reason);
    void voice_error(media::Error&& error);
    void voice_devices(media::Devices&& devices);
    void advance(RequestId request, VoiceJoinFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, VoiceStatesFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, VoiceSelfFlow& flow, net::HttpResult&& result);
    void voice_join_failed(RequestId request, Failure reason);
    void finish_voice_states(const std::string& origin, std::optional<std::vector<VoiceState>>&& states);
    void voice_self_finished(std::optional<Failure> failure);
    bool ensure_media();
    void request_voice_token();
    void refuse_voice(RequestId request, std::string code, std::string message);

    // Each refuses the request when it answers false.
    [[nodiscard]] bool require_voice(RequestId request);
    [[nodiscard]] bool require_media(RequestId request);
    [[nodiscard]] bool audio_ready() const noexcept;
    void devices_loaded(AudioKind kind);
    void publish_voice(const VoiceCall& call, VoiceConnection state, const std::string& reason);

    void end_voice(const std::string& reason);

    void end_voice_in(const std::string& origin, const std::string& reason);
    void finish_voice(const std::string& reason);
    void preload_audio_devices();
    void ask_devices(RequestId request, DeviceRequest device_request);
    void apply_voice_audio();
    void apply_voice_processing();
    void restore_voice_setting(const Setting& setting);
    void save_voice_setting(const std::string& key, const std::string& value);
    void report_voice_self();
    void run_voice();

    void handle_set_video(SetVideo&& command);
    void set_local_video(VideoSource source, LocalVideoState state);
    void local_video_changed(const voice::LocalVideo& video);
    void video_failed(VideoSource source, voice::Error&& error);
    void restore_video();
    [[nodiscard]] bool sync_app_audio();
    void stop_screen_audio(std::string message);
    void handle_watch_shareable_apps(WatchShareableApps&& command);
    void handle_watch_video(WatchVideo&& command);
    void handle_unwatch_video(UnwatchVideo&& command);
    void watch_in_room(const VideoKey& key);
    void mark_watched(const VideoKey& key, bool watched);
    void video_track_published(voice::TrackPublished&& track);
    void video_track_unpublished(const voice::TrackUnpublished& track);
    void publish_video_tracks();
    void load_voice_states(const std::string& origin);

    // False if malformed.
    bool apply_voice_frame(const std::string& origin, net::guild_api::VoiceStateData&& data);
    void publish_voice_states(const std::string& origin);
    void drop_voice_states(const std::string& origin);

    void handle_presence(SetPresence&& command);
    void report_presence(const std::string& origin);
    void advance(RequestId request, PresenceReportFlow& flow, net::HttpResult&& result);
    void presence_report_failed(const PresenceReportFlow& flow);
    void run_presence();
    void consider_presence(const std::function<void(WallTime)>& consider);
    void load_presences(const std::string& origin);
    void advance(RequestId request, PresencesFlow& flow, net::HttpResult&& result);
    void finish_presences(const std::string& origin, std::optional<std::vector<MemberPresence>>&& presences);

    // False if malformed.
    bool apply_presence_frame(const std::string& origin, net::guild_api::PresenceData&& data);
    void publish_presences(const std::string& origin);

    void drop_presences(const std::string& origin);

    // At shutdown; waits briefly for the answers.
    void say_goodbye();

    void handle_typing(SendTyping&& command);
    void advance(RequestId request, TypingFlow& flow, net::HttpResult&& result);

    // The next keystroke there is reported at once.
    void typing_sent(const std::string& origin, const std::string& channel_id);

    // False if malformed.
    bool apply_typing_frame(const std::string& origin, net::guild_api::TypingData&& data);

    void typing_stopped(const std::string& origin, const std::string& channel_id, const std::string& member_id);
    void run_typing();
    void consider_typing(const std::function<void(WallTime)>& consider) const;
    void publish_typing(const std::string& origin, const std::string& channel_id);

    void drop_typing(const std::string& origin);

    void handle_search(SearchMessages&& command);
    void advance(RequestId request, SearchFlow& flow, net::HttpResult&& result);

    void handle_search_gifs(SearchGifs&& command);
    void advance(RequestId request, GifSearchFlow& flow, net::HttpResult&& result);
    void handle_fetch_gif(FetchGif&& command);
    void advance(RequestId request, GifFetchFlow& flow, net::HttpResult&& result);
    void handle_fetch_linked_image(FetchLinkedImage&& command);
    void handle_open_media(OpenMedia&& open);
    void close_media();
    void advance(RequestId request, LinkedImageFlow& flow, net::HttpResult&& result);

    void handle_sign_out(SignOut&& command);
    void start_account(RequestId request, AccountFlow flow, const std::function<net::HttpRequest(const std::string&, const std::string&)>& build);
    void advance(RequestId request, AccountFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, AvatarFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, RevokeFlow& flow, net::HttpResult&& result);
    void account_failed(RequestId request, const AccountFlow& flow, Failure failure);
    void avatar_failed(const AvatarFlow& flow);

    void handle_fetch_avatar(FetchAvatar&& command);
    void handle_fetch_guild_icon(FetchGuildIcon&& command);
    void advance(RequestId request, GuildIconFlow& flow, net::HttpResult&& result);
    void handle_fetch_guild_emoji(FetchGuildEmoji&& command);
    void advance(RequestId request, GuildEmojiFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, MemberAvatarFlow& flow, net::HttpResult&& result);
    void member_avatar_finished(const std::string& url, std::optional<Failure> failure);
    void run_member_avatars();

    void handle_fetch_profile(FetchProfile&& command);
    void advance(RequestId request, ProfileFlow& flow, net::HttpResult&& result);
    void profile_finished(const ProfileKey& key, std::expected<PublicProfile, Failure> outcome);

    void apply_me(net::id_api::MeResponse&& me);
    void apply_profile(net::id_api::ProfileResponse&& profile);
    void account_changed();
    void fetch_avatar();

    void forget_account(Failure reason, bool revoke_id_session);

    // All but the revocations.
    void cancel_account_flows();

    void clear_account_state();

    void discovered(RequestId request, JoinFlow& flow, net::guild_api::Discovery&& discovery);
    void request_challenge(RequestId request, JoinFlow& flow);

    // At most one load per guild at a time; asking again meanwhile loads once more when it ends.
    void load_guild(const std::string& origin);
    void load_failed(const LoadFlow& flow, Failure failure);
    void load_finished(const std::string& origin, bool loaded);
    void resume_updated(const std::string& origin);

    void apply_member_event(const std::string& origin, const net::guild_api::EventFrame& frame);

    void publish_state(const std::string& origin, std::shared_ptr<const GuildState> state);
    void flush_state(const std::string& origin);
    void run_state_saves(bool everything);

    void run_polls();
    void start_poll(const std::string& origin);
    void polled(const std::string& origin, net::guild_api::PollResponse&& answer);
    void poll_failed(const PollFlow& flow, const Failure& failure);
    void schedule_poll(const std::string& origin, bool now);
    void save_poll_stats(const std::string& origin);

    [[nodiscard]] std::ranges::subrange<std::map<ViewKey, Window>::iterator> channel_windows(const std::string& origin, const std::string& channel_id);
    void load_history(const ViewKey& key, HistoryFlow::Kind kind, RequestId reply_to, std::optional<std::int64_t> around = std::nullopt);
    void history_failed(const HistoryFlow& flow, Failure failure);
    void reload_windows(const std::string& origin);
    void reload_if_asked(const ViewKey& key);
    void publish_window(const ViewKey& key);
    void publish_channel_of(const PendingMessage& message);
    // Only where it is new or newer than what the view shows; `publish_all` publishes the other
    // views too.
    void apply_message(const std::string& origin, Message&& message, bool publish_all = false);
    void apply_message_event(const std::string& origin, const net::guild_api::EventFrame& frame);
    void apply_reactions_event(const std::string& origin, const net::guild_api::EventFrame& frame);
    void apply_embeds_event(const std::string& origin, const net::guild_api::EventFrame& frame);
    void apply_pins_event(const std::string& origin, const net::guild_api::EventFrame& frame);
    void show_pinned(const std::string& origin, const std::string& channel_id, const std::string& message_id, bool pinned);
    // Whether the open channel changed.
    bool show_reaction(const ReactionFlow& flow, bool add);
    void reaction_failed(RequestId request, const ReactionFlow& flow, Failure reason);
    PendingMessage queue_message(SendMessage&& command);
    void run_unsent();
    void start_send(Outgoing& outgoing);
    void message_sent(const std::string& origin, const std::string& client_message_id, Message&& message);
    void send_failed(const SendFlow& flow, const Failure& failure);
    void save_outgoing(const Outgoing& outgoing);
    void thumbnail_finished(const ThumbnailFlow& flow);
    void download_finished(const DownloadFlow& flow, std::optional<Failure> failure);
    [[nodiscard]] std::filesystem::path attachment_path(const std::string& origin, const std::string& name) const;
    [[nodiscard]] std::string new_uuid();

    void activate(const std::string& origin);
    void deactivate(const std::string& origin);
    void run_live();
    void connect_live(const std::string& origin);
    void open_socket(const std::string& origin);
    void socket_frame(const std::string& origin, std::string&& text);
    void socket_closed(const std::string& origin, net::SocketClosed&& closed);
    void reconnect_later(const std::string& origin, std::optional<std::chrono::seconds> retry_after);
    void apply_event(const std::string& origin, net::guild_api::EventFrame&& frame);
    void apply_buffered(const std::string& origin);
    void live_state_loaded(const std::string& origin, bool loaded);
    [[nodiscard]] std::optional<WallTime> next_live_deadline() const;

    [[nodiscard]] WallTime wall_now() const;
    void schedule(const std::string& origin, bool renew_now);
    void run_upkeep();
    void check_guild(const std::string& origin);
    void check_keep_alive();
    void start_upkeep(const std::string& origin, UpkeepFlow::Step step);
    void apply_session(const UpkeepFlow& flow, net::guild_api::Session&& session);
    void upkeep_failed(const UpkeepFlow& flow, const Failure& failure);
    void keep_alive_failed(const KeepAliveFlow& flow, const Failure& failure);

    [[nodiscard]] bool current_id_token(const std::string& token) const;
    void lose_guild(const std::string& origin, Failure reason);
    void forget_guild(const std::string& origin, Failure reason, Event announcement);
    void revalidate_soon(const std::string& origin);

    void update_connections();
    [[nodiscard]] GuildConnection connection(const std::string& origin) const;
    void check_profile(const std::string& origin);
    void check_profiles();
    void sign_out(Failure reason);
    void signed_in();
    [[nodiscard]] WallTime retry_at(int failures, const Failure& failure);
    [[nodiscard]] std::chrono::milliseconds jitter(std::chrono::milliseconds limit);
    [[nodiscard]] RequestId internal_request() noexcept;

    // False, after failing the flow, if the network thread cannot take it.
    bool send(RequestId request, net::HttpRequest http_request);

    // Every request with a guild session goes through here, so observe_guild_response sees each
    // answer before the flow does. False, after failing the flow, without a session or when the
    // network thread cannot take it.
    bool send_guild(RequestId request, const std::string& origin, net::HttpRequest http_request);

    // Binguschat-Revalidation-Due starts revalidation; identity_revalidation_required starts it at
    // once (recovery); invalid_session and member_banned end the session; client_outdated and
    // server_outdated pause the guild.
    void observe_guild_response(const std::string& origin, const net::HttpResult& result);

    void fail(RequestId request, Failure failure);
    void cancel_transfer(std::uint64_t request);

    void save(storage::StorageMessage message);
    void run_cache_sweep();

    std::shared_ptr<Outbox> outbox_;
    net::HttpClient* http_;
    net::OriginPolicy policy_;
    Address<storage::StorageMessage> storage_;
    std::optional<Address<CoordinatorMessage>> self_;
    std::unordered_map<std::uint64_t, Flow> flows_;
    std::unordered_map<std::uint64_t, net::HttpRequestId> transfers_;

    // Closed when the core stops: they use the HTTP client.
    std::vector<std::weak_ptr<RangeStream>> media_streams_;

    std::unordered_map<std::uint64_t, std::string> guild_requests_;
    std::optional<storage::IdSessionRecord> id_session_;

    // Kept when the ID session ends.
    std::optional<storage::AccountOwner> owner_;

    std::unordered_map<std::string, storage::GuildRecord> guilds_;

    std::unordered_map<std::string, Upkeep> upkeep_;
    std::unordered_map<std::string, Polling> polls_;
    std::unordered_map<std::string, Live> live_;

    // Last published.
    std::unordered_map<std::string, GuildConnection> connections_;

    OutgoingQueue unsent_;

    std::map<ViewKey, Window> windows_;

    std::map<ProfileKey, CachedProfile> profiles_;
    std::map<ProfileKey, std::vector<RequestId>> profile_waiting_;

    std::optional<std::filesystem::path> cache_directory_;

    std::shared_ptr<DebugLog> debug_;
    DownloadQueue downloads_;

    // Socket events that arrived while the guild's state was loading.
    std::unordered_map<std::string, std::vector<net::guild_api::EventFrame>> buffered_;
    std::uint64_t next_generation_ = 1;

    // Never modified once published.
    std::unordered_map<std::string, std::shared_ptr<const GuildState>> states_;

    // When each changed state is due to be written.
    std::unordered_map<std::string, WallTime> unsaved_states_;
    std::unordered_set<std::string> loading_;
    std::unordered_set<std::string> reload_;

    // Guilds that refused our protocol version, until their state loads again.
    std::unordered_set<std::string> outdated_;
    KeepAlive keep_alive_;
    std::function<WallTime()> wall_clock_;
    std::mt19937_64 random_;

    std::shared_ptr<VideoHub> video_;

    // The engine starts with the first voice command.
    std::unique_ptr<media::MediaEngine> media_;

    // Feeds the engine, so it goes first.
    std::unique_ptr<media::AppAudio> app_audio_;
    std::uint64_t app_audio_instance_ = 0;

    MicrophoneCheck check_mode_ = MicrophoneCheck::OFF;
    RequestId check_request_;
    std::unique_ptr<voice::Room> room_;
    std::uint64_t voice_connection_ = 0;
    std::optional<VoiceCall> voice_;
    VoiceSettings voice_settings_;
    SetVoiceProcessing voice_processing_;
    bool hardware_encoding_ = true;
    bool voice_muted_ = false;
    bool voice_deafened_ = false;
    std::map<std::string, float, std::less<>> screen_volumes_;

    // Percent by user (issuer, subject); the default is never kept.
    std::map<std::pair<std::string, std::string>, int> member_volumes_;

    std::unordered_map<std::uint64_t, DeviceRequest> device_requests_;
    std::array<std::optional<RequestId>, 2> selecting_;

    // Calls wait until both kinds have answered, with a list or an error.
    std::array<bool, 2> devices_loaded_ = { false, false };

    bool preload_audio_ = false;
    KlipyConfig klipy_;
    std::vector<std::string> speaking_;
    bool voice_self_in_flight_ = false;
    bool voice_self_dirty_ = false;
    int voice_self_attempts_ = 0;
    std::optional<WallTime> voice_self_retry_at_;

    // Active guilds only.
    LiveList<std::vector<VoiceState>, net::guild_api::VoiceStateData> voice_states_;

    struct PresenceReport {
        std::optional<WallTime> next_attempt;
        std::optional<PresenceStatus> reported;
        bool in_flight = false;
        bool dirty = false;
        int failures = 0;
    };

    // Unset until the UI sets a status.
    std::optional<PresenceStatus> presence_;
    std::unordered_map<std::string, PresenceReport> presence_reports_;

    // Active guilds only.
    LiveList<std::vector<MemberPresence>, net::guild_api::PresenceData> presences_;

    struct Typist {
        std::string member_id;
        WallTime expires;
    };

    // By origin and channel, in the order they started; active guilds only.
    std::unordered_map<std::string, std::unordered_map<std::string, std::vector<Typist>>> typing_;

    std::map<std::pair<std::string, std::string>, WallTime> typing_reported_;

    // Internal request IDs have the top bit set, so they never collide with the UI's.
    std::uint64_t next_internal_ = std::uint64_t { 1 } << 63;

    WallTime next_cache_sweep_;

    std::uint64_t handled_ = 0;
};

} // namespace binguschat::core::detail
