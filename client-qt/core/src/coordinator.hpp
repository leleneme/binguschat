// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/actor.hpp"
#include "binguschat/core/core.hpp"
#include "net/api.hpp"
#include "net/guild_socket.hpp"
#include "net/http_client.hpp"
#include "net/origin.hpp"
#include "net/protocol.hpp"
#include "debug_log.hpp"
#include "downloads.hpp"
#include "live_list.hpp"
#include "outbox.hpp"
#include "outgoing_queue.hpp"
#include "poll_ranking.hpp"
#include "storage/storage.hpp"
#include "video_hub.hpp"
#include "voice_engine.hpp"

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

// An HTTP exchange started by the coordinator has finished.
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

// The cache answered for an open channel.
struct CachedChannelLoaded {
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
    storage::CachedChannel cached;
};

// A view's message with this ID, or the end.
[[nodiscard]] inline std::vector<std::shared_ptr<const Message>>::iterator find_shown(std::vector<std::shared_ptr<const Message>>& messages, std::string_view id)
{
    return std::ranges::find(messages, id, [](const std::shared_ptr<const Message>& message) -> const std::string& { return message->id; });
}

using CoordinatorMessage = std::variant<Command, HttpDone, SocketReport, CachedChannelLoaded, VoiceEngineEvent>;

// How a failed API call is reported to the UI.
[[nodiscard]] Failure failure_from_http(const net::HttpError& error);
[[nodiscard]] Failure failure_from(const net::ApiFailure& failure);

// Converts a message as the guild sends it, or fails if any part of it is malformed.
[[nodiscard]] std::expected<Message, Failure> to_message(net::guild_api::MessageData&& data);

// What a guild management request answers with.
enum class ManageAnswer {
    NOTHING,
    CREATED,
    BANS,
    INVITES,
    INVITE,
    AUDIT,
};

// The coordinator's behavior: it owns all client state and is only ever touched by its own thread.
// It never performs I/O; the network thread does that and reports back through its inbox.
//
// Multi-step work (sign-in, joining a guild, session upkeep) runs as flows keyed by a request ID:
// the command's, or an internal one for background work. Each step starts at most one HTTP
// request; its HttpDone advances the flow.
//
// Session upkeep (client spec §6) runs on the actor's timers: guild sessions are renewed daily and
// revalidated from about day 20 of their 30-day freshness, the ID session is refreshed daily.
// Schedules use wall-clock time, because server deadlines are wall-clock times.
//
// Voice (client spec §6, voice): the coordinator owns the one VoiceEngine, created when the first voice
// command arrives, and the one call. The engine's events come back through the inbox like network
// results. Voice states per guild are kept here and published as VoiceStatesChanged rather than in
// GuildState, which is saved and republished whole.
//
// Guilds the user is viewing are active (client spec §6, guild connections): each has a live event
// socket on its own thread, and its events are applied to the published state. Every other guild
// is polled in the background, at a pace set by its ranking tier.
// Where an account's avatar is kept in the cache directory: one folder per ID server, the image under
// its own (content-addressed) name. Unset when the account has no avatar, or its URL is not one of
// the ID server's own avatars.
[[nodiscard]] std::optional<std::filesystem::path> avatar_path(const std::filesystem::path& cache_directory, const std::string& issuer,
    const std::string& url);
[[nodiscard]] std::optional<std::filesystem::path> avatar_path(const std::filesystem::path& cache_directory, const Account& account);

// Whether `url` is a picture on the ID server's own /avatars/ path, as the server publishes it.
[[nodiscard]] bool is_issuer_avatar(const std::string& issuer, const std::string& url);

// A message as the guild's JSON describes it; unset if it is not one.
[[nodiscard]] std::optional<Message> parse_message(const std::string& json);

class Coordinator {
public:
    // Starts from what storage restored, and sends every change back to it. An empty wall_clock
    // means the system clock.
    Coordinator(std::shared_ptr<Outbox> outbox, net::HttpClient& http, net::OriginPolicy policy,
        Address<storage::StorageMessage> storage, storage::StoredState restored, std::function<WallTime()> wall_clock,
        std::shared_ptr<VideoHub> video, std::optional<std::filesystem::path> cache_directory = std::nullopt,
        std::shared_ptr<DebugLog> debug = nullptr, bool preload_audio = false);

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

        // As the user gave it, normalized.
        std::string requested;

        // The origin every later step uses: `requested`, or the one hop the user confirmed.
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

        // PROOF: the ID session token asked with, so an answer about an older session is told apart.
        std::string id_token = { };
    };

    struct KeepAliveFlow {
        std::string id_token;
    };

    // Loading one guild's state: the snapshot, then the member list page by page.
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
            // The page that ends at a given message.
            AROUND,
        };

        Kind kind = Kind::LATEST;
        std::string origin;
        std::string channel_id;
        std::uint64_t view = 0;

        // The window's generation when the page was asked for; a page for an older one is dropped.
        std::uint64_t generation = 0;

        // The command that asked, if any (a reload has none).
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

    struct DownloadFlow {
        std::string origin;
        std::string attachment_id;
    };

    struct MessageActionFlow {
        std::string origin;
        std::string channel_id;
        std::string message_id;
        bool deleting = false;
    };

    // Adding or removing the user's reaction. `shown` when the open channel already shows it, so a
    // refusal takes it back.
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

        // REVOKE: the session it ends.
        std::string session_id = { };

        // The ID session token asked with.
        std::string id_token = { };
    };

    struct AvatarFlow {
        std::string url;
    };

    struct MemberAvatarFlow {
        std::string url;
    };

    struct ProfileFlow {
        std::string issuer;
        std::string subject;
    };

    // Asking a guild for a token to join a voice channel; also the second try after a lost connection.
    struct VoiceJoinFlow { };

    struct VoiceStatesFlow {
        std::string origin;
    };

    struct VoiceSelfFlow { };

    // A revocation sent while signing out. Nothing waits for it, and nothing depends on its answer.
    struct RevokeFlow { };

    struct PresenceReportFlow {
        std::string origin;
        PresenceStatus status = PresenceStatus::ONLINE;
    };

    struct PresencesFlow {
        std::string origin;
    };

    // Telling a guild the user is typing. Nothing depends on the answer.
    struct TypingFlow { };

    using Flow = std::variant<SignInFlow, JoinFlow, UpkeepFlow, KeepAliveFlow, LoadFlow, PollFlow, HistoryFlow, SendFlow, UploadFlow,
        DownloadFlow, MessageActionFlow, ReactionFlow, ManageFlow, LeaveFlow, SearchFlow, PinListFlow, PinFlow, AccountFlow, AvatarFlow, RevokeFlow, MemberAvatarFlow, ProfileFlow,
        VoiceJoinFlow, VoiceStatesFlow, VoiceSelfFlow, PresenceReportFlow, PresencesFlow, TypingFlow>;

    // The background schedule of one guild session. Not persisted: rebuilt at startup.
    struct Upkeep {
        // When revalidation starts: about day 20 of 30, with jitter so clients spread out.
        WallTime revalidate_from;

        // The earliest next renewal, revalidation or retry.
        WallTime next_attempt;

        // The last successful revalidation, if any since startup.
        std::optional<WallTime> revalidated_at;

        int failures = 0;
        bool in_flight = false;

        // The account profile version a revalidation was last started for, so a guild that keeps an
        // older profile is asked once per version.
        std::int64_t profile_requested = 0;
    };

    struct KeepAlive {
        WallTime next_attempt;
        std::optional<WallTime> refreshed_at;
        int failures = 0;
        bool in_flight = false;
    };

    // The polling schedule of one guild. Its statistics are persisted with the guild record; this is
    // rebuilt at startup.
    struct Polling {
        WallTime next_attempt;
        int failures = 0;
        bool in_flight = false;

        // The guild no longer has the events after our cursors: start again from its head.
        bool from_head = false;

        // Half the guild's event retention, from its last answer: no pause may be longer.
        std::optional<std::chrono::milliseconds> max_pause;

        // A poll was answered since startup.
        bool answered = false;
    };

    // An active guild: its event socket, or what it waits for before opening one.
    struct Live {
        std::unique_ptr<net::GuildSocket> socket;
        std::uint64_t generation = 0;

        // The guild's ready frame arrived on the current socket; when, until the socket ends.
        bool ready = false;
        std::optional<WallTime> ready_at;

        // The socket opens once the guild's state has loaded.
        bool awaiting_state = false;

        // Without a socket and not awaiting state: when to connect again.
        WallTime reconnect_at { };
        int failures = 0;

        // The applied cursor was last saved then.
        WallTime saved_at { };

        // The socket opened after the state loaded again: events were skipped, so open channels
        // reload once the guild says it is ready.
        bool fresh_state = false;
    };

    // An open view of a channel.
    struct Window {
        ChannelMessages data;
        bool loading = false;

        // The guild's latest page arrived; the cache no longer speaks for this channel.
        bool fetched = false;

        // A resync came while a page was loading: the latest page is loaded again once it ends.
        bool reload = false;

        // The latest page is on its way.
        bool latest = false;

        // New messages that came while the latest page was on its way to a window without them.
        std::vector<Message> later;

        // A new message was left out while a page was loading: the newer page may not have it.
        bool missed = false;

        // Raised when the window is replaced by a page around a message.
        std::uint64_t generation = 0;
    };

    struct VideoKey {
        std::string member_id;
        VideoSource source = VideoSource::CAMERA;

        auto operator<=>(const VideoKey&) const = default;
    };

    // The quality each view of a track asks for, and what the engine was last told.
    struct VideoWatch {
        std::map<std::uint64_t, VideoQuality> views;
        std::optional<VideoQuality> sent;
    };

    // The call: at most one, in any guild.
    struct VoiceCall {
        enum class Phase {
            // Waiting for the audio devices to load, before the guild hears of the call.
            PREPARING,
            // Waiting for the guild's token.
            REQUESTING,
            // The engine has the token.
            CONNECTING,
            CONNECTED,
            RECONNECTING,
        };

        std::string origin;
        std::string channel_id;

        // The JoinVoice that started it, which failures are reported against.
        RequestId request;
        Phase phase = Phase::REQUESTING;

        // The token request in flight, if any.
        std::optional<RequestId> token_request;

        // A fresh token was asked for after the connection was lost; once per connected call.
        bool renewing = false;
        bool renewed = false;

        // The camera the user wants for the call, published after every connect.
        std::optional<SetCamera> camera;
        LocalVideoState local_video = LocalVideoState::OFF;

        // Likewise the screen.
        std::optional<SetScreen> screen;
        LocalVideoState local_screen = LocalVideoState::OFF;

        // The UI is choosing which applications to share the sound of.
        bool watching_apps = false;

        // The video of the others, in the order it was published.
        std::vector<VideoTrack> video_tracks;
        std::map<VideoKey, VideoWatch> watches;
    };

    // Device choices, kept in the settings store.
    struct VoiceSettings {
        std::optional<std::string> input;
        std::optional<std::string> output;
    };

    // A device command the engine has not answered yet. A selection carries the device chosen; a quiet
    // command, which nobody asked for, keeps its failure to itself.
    struct DeviceRequest {
        AudioKind kind = AudioKind::INPUT;
        std::optional<std::string> selecting;
        bool quiet = false;
    };

    using ChannelKey = std::pair<std::string, std::string>;

    // One view of a channel, as the UI numbered it.
    struct ViewKey {
        std::string origin;
        std::string channel_id;
        std::uint64_t view = 0;

        auto operator<=>(const ViewKey&) const = default;
    };

    // An ID server's origin and a user's account ID.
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

    // Messages, in coordinator_messages.cpp.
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
    void advance(RequestId request, DownloadFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, MessageActionFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, ReactionFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, PinFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, PinListFlow& flow, net::HttpResult&& result);

    // Guild management, in coordinator_manage.cpp.
    void handle_manage(ManageGuild&& command);
    void advance(RequestId request, ManageFlow& flow, net::HttpResult&& result);
    void handle_leave(LeaveGuild&& command);
    void advance(RequestId request, LeaveFlow& flow, net::HttpResult&& result);

    // Voice, in coordinator_voice.cpp.
    void handle_join_voice(JoinVoice&& command);
    void handle_leave_voice(LeaveVoice&& command);
    void handle_voice_muted(SetVoiceMuted&& command);
    void handle_voice_deafened(SetVoiceDeafened&& command);
    void handle_screen_volume(SetScreenVolume&& command);
    void handle_list_devices(ListAudioDevices&& command);
    void handle_select_device(SelectAudioDevice&& command);
    void handle_voice_processing(SetVoiceProcessing&& command);
    void handle_check_microphone(CheckMicrophone&& command);
    void handle_voice_event(VoiceEngineEvent&& event);
    void voice_connected();
    void voice_disconnected(const std::string& reason);
    void voice_error(voice::Error&& error);
    void voice_devices(voice::Devices&& devices);
    void advance(RequestId request, VoiceJoinFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, VoiceStatesFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, VoiceSelfFlow& flow, net::HttpResult&& result);
    void voice_join_failed(RequestId request, Failure reason);
    void finish_voice_states(const std::string& origin, std::optional<std::vector<VoiceState>>&& states);
    void voice_self_finished(std::optional<Failure> failure);
    bool ensure_engine();
    void request_voice_token();
    [[nodiscard]] bool audio_ready() const noexcept;
    void devices_loaded(AudioKind kind);
    void start_prepared_call();
    void publish_voice(const VoiceCall& call, VoiceConnection state, const std::string& reason);

    // Ends the call, telling the engine, and publishes why.
    void end_voice(const std::string& reason);

    // Ends the call if it is in this guild.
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

    // Video, in coordinator_video.cpp.
    void handle_set_camera(SetCamera&& command);
    void handle_set_screen(SetScreen&& command);
    void handle_watch_shareable_apps(WatchShareableApps&& command);
    void handle_watch_video(WatchVideo&& command);
    void handle_unwatch_video(UnwatchVideo&& command);
    void video_track_published(voice::TrackPublished&& track);
    void video_track_unpublished(const voice::TrackUnpublished& track);
    void video_track_muted(const voice::TrackMuted& track);
    void video_track_resized(const voice::TrackResized& track);
    // The request that turned on a camera or screen that failed to publish, which then stays off.
    std::optional<RequestId> video_error(const voice::Error& error);
    // Screen audio that could not be sent; the screen goes on without it. False when it is not about that.
    bool screen_audio_error(voice::Error& error);

    // Tells the engine what the call wants after it connects, and forgets the tracks of the old session.
    void start_video();

    // Forgets the call's video and tells the UI.
    void finish_video(VoiceCall& call);
    void send_watch(const VideoKey& key, VideoWatch& watch);
    void set_local_video(VideoSource source, LocalVideoState state);
    void send_screen();
    void stop_screen();
    void publish_video_tracks();
    [[nodiscard]] std::string voice_self_id() const;
    void load_voice_states(const std::string& origin);

    // Applies a voice frame from the socket; false if it is malformed.
    bool apply_voice_frame(const std::string& origin, net::guild_api::VoiceStateData&& data);
    void publish_voice_states(const std::string& origin);
    // Forgets the guild's voice states and tells the UI they are gone.
    void drop_voice_states(const std::string& origin);

    // Presence, in coordinator_presence.cpp.
    void handle_presence(SetPresence&& command);
    void report_presence(const std::string& origin);
    void advance(RequestId request, PresenceReportFlow& flow, net::HttpResult&& result);
    void presence_report_failed(const PresenceReportFlow& flow);
    void run_presence();
    void consider_presence(const std::function<void(WallTime)>& consider);
    void load_presences(const std::string& origin);
    void advance(RequestId request, PresencesFlow& flow, net::HttpResult&& result);
    void finish_presences(const std::string& origin, std::optional<std::vector<MemberPresence>>&& presences);

    // Applies a presence frame from the socket; false if it is malformed.
    bool apply_presence_frame(const std::string& origin, net::guild_api::PresenceData&& data);
    void publish_presences(const std::string& origin);

    // Forgets the guild's presences and tells the UI they are gone.
    void drop_presences(const std::string& origin);

    // Tells every guild the user went offline, waiting briefly for the answers. At shutdown.
    void say_goodbye();

    // Typing, in coordinator_typing.cpp.
    void handle_typing(SendTyping&& command);
    void advance(RequestId request, TypingFlow& flow, net::HttpResult&& result);

    // The user sent a message there: the next keystroke is reported at once.
    void typing_sent(const std::string& origin, const std::string& channel_id);

    // Applies a typing frame from the socket; false if it is malformed.
    bool apply_typing_frame(const std::string& origin, net::guild_api::TypingData&& data);

    // The author of a new message stopped typing in its channel.
    void typing_stopped(const std::string& origin, const std::string& channel_id, const std::string& member_id);
    void run_typing();
    void consider_typing(const std::function<void(WallTime)>& consider) const;
    void publish_typing(const std::string& origin, const std::string& channel_id);

    // Forgets who is typing in the guild and tells the UI.
    void drop_typing(const std::string& origin);

    // Message search, in coordinator_search.cpp.
    void handle_search(SearchMessages&& command);
    void advance(RequestId request, SearchFlow& flow, net::HttpResult&& result);

    // The account, in coordinator_account.cpp.
    void handle_sign_out(SignOut&& command);
    void start_account(RequestId request, AccountFlow flow, const std::function<net::HttpRequest(const std::string&, const std::string&)>& build);
    void advance(RequestId request, AccountFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, AvatarFlow& flow, net::HttpResult&& result);
    void advance(RequestId request, RevokeFlow& flow, net::HttpResult&& result);
    void account_failed(RequestId request, const AccountFlow& flow, Failure failure);
    void avatar_failed(const AvatarFlow& flow);

    // Members' avatars.
    void handle_fetch_avatar(FetchAvatar&& command);
    void advance(RequestId request, MemberAvatarFlow& flow, net::HttpResult&& result);
    void member_avatar_finished(const std::string& url, std::optional<Failure> failure);
    void run_member_avatars();

    // Users' public profiles, in coordinator_profiles.cpp.
    void handle_fetch_profile(FetchProfile&& command);
    void advance(RequestId request, ProfileFlow& flow, net::HttpResult&& result);
    void profile_finished(const ProfileKey& key, std::expected<PublicProfile, Failure> outcome);

    // Takes the ID server's description of the account (from /me or a profile change), saves it,
    // publishes it, and fetches a new avatar.
    void apply_me(net::id_api::MeResponse&& me);
    void apply_profile(net::id_api::ProfileResponse&& profile);
    void account_changed();
    void fetch_avatar();

    // Signing out on request: revokes the sessions in the background, forgets the account's data and
    // tells the UI (SignedOut with `requested`).
    void forget_account(Failure reason, bool revoke_id_session);

    // Every request but the revocations.
    void cancel_account_flows();

    // Everything held for the signed-in account's guilds, in memory, and what is running for them.
    void clear_account_state();

    void discovered(RequestId request, JoinFlow& flow, net::guild_api::Discovery&& discovery);
    void request_challenge(RequestId request, JoinFlow& flow);

    // Guild state, in coordinator_guilds.cpp. A load runs at most once per guild at a time; asking
    // again while one runs loads once more when it ends.
    void load_guild(const std::string& origin);
    void load_failed(const LoadFlow& flow, Failure failure);
    void load_finished(const std::string& origin, bool loaded);

    // Applies a member.* event from the socket to the published state.
    void apply_member_event(const std::string& origin, const net::guild_api::EventFrame& frame);

    // Keeps, saves and publishes a new state of the guild.
    void publish_state(const std::string& origin, std::shared_ptr<const GuildState> state);
    void flush_state(const std::string& origin);
    void run_state_saves(bool everything);

    // Background polling, in coordinator_polls.cpp.
    void run_polls();
    void start_poll(const std::string& origin);
    void polled(const std::string& origin, net::guild_api::PollResponse&& answer);
    void poll_failed(const PollFlow& flow, const Failure& failure);
    void schedule_poll(const std::string& origin, bool now);
    void save_poll_stats(const std::string& origin);

    // Messages, in coordinator_messages.cpp.
    [[nodiscard]] std::ranges::subrange<std::map<ViewKey, Window>::iterator> channel_windows(const std::string& origin, const std::string& channel_id);
    void load_history(const ViewKey& key, HistoryFlow::Kind kind, RequestId reply_to, std::optional<std::int64_t> around = std::nullopt);
    void history_failed(const HistoryFlow& flow, Failure failure);
    void reload_windows(const std::string& origin);
    void reload_if_asked(const ViewKey& key);
    void publish_window(const ViewKey& key);
    void publish_channel_of(const PendingMessage& message);
    // Puts a message into the open views of its channel where it is new or newer than what they
    // show, and publishes those; `publish_all` publishes the other views too.
    void apply_message(const std::string& origin, Message&& message, bool publish_all = false);
    void apply_message_event(const std::string& origin, const net::guild_api::EventFrame& frame);
    void apply_reactions_event(const std::string& origin, const net::guild_api::EventFrame& frame);
    void apply_pins_event(const std::string& origin, const net::guild_api::EventFrame& frame);
    // Marks a loaded message pinned or not, in the open channel and the cache.
    void show_pinned(const std::string& origin, const std::string& channel_id, const std::string& message_id, bool pinned);
    // Adds or removes the user's reaction in the open channel; returns whether that changed it.
    bool show_reaction(const ReactionFlow& flow, bool add);
    void reaction_failed(RequestId request, const ReactionFlow& flow, Failure reason);
    PendingMessage queue_message(SendMessage&& command);
    void run_unsent();
    void start_send(Outgoing& outgoing);
    void message_sent(const std::string& origin, const std::string& client_message_id, Message&& message);
    void send_failed(const SendFlow& flow, const Failure& failure);
    void save_outgoing(const Outgoing& outgoing);
    void download_finished(const DownloadFlow& flow, std::optional<Failure> failure);
    [[nodiscard]] std::filesystem::path attachment_path(const std::string& origin, const std::string& attachment_id) const;
    [[nodiscard]] std::string new_uuid();

    // Active guilds, in coordinator_live.cpp.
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

    // Session upkeep, in coordinator_upkeep.cpp.
    [[nodiscard]] WallTime wall_now() const;
    void schedule(const std::string& origin, bool renew_now);
    void run_upkeep();
    void check_guild(const std::string& origin);
    void check_keep_alive();
    void start_upkeep(const std::string& origin, UpkeepFlow::Step step);
    void apply_session(const UpkeepFlow& flow, net::guild_api::Session&& session);
    void upkeep_failed(const UpkeepFlow& flow, const Failure& failure);
    void keep_alive_failed(const KeepAliveFlow& flow, const Failure& failure);

    // Whether a request made with this ID session token speaks for the session held now.
    [[nodiscard]] bool current_id_token(const std::string& token) const;
    void lose_guild(const std::string& origin, Failure reason);
    void forget_guild(const std::string& origin, Failure reason, Event announcement);
    void revalidate_soon(const std::string& origin);

    // Publishes GuildConnectionChanged for every guild whose connection differs from the last one sent.
    void update_connections();
    [[nodiscard]] GuildConnection connection(const std::string& origin) const;
    void check_profile(const std::string& origin);
    void check_profiles();
    void sign_out(Failure reason);
    void signed_in();
    [[nodiscard]] WallTime retry_at(int failures, const Failure& failure);
    [[nodiscard]] std::chrono::milliseconds jitter(std::chrono::milliseconds limit);
    [[nodiscard]] RequestId internal_request() noexcept;

    // Starts an HTTP request whose result comes back as HttpDone for this request. Returns false,
    // after failing the flow, if the network thread cannot take it.
    bool send(RequestId request, net::HttpRequest http_request);

    // The guild-call path: every request made with a guild session goes through here. It adds the
    // session's bearer token, and when the answer arrives, before the flow sees it, applies what any
    // guild response says about the session (observe_guild_response). Returns false, after failing
    // the flow, if there is no such session or the network thread cannot take the request.
    bool send_guild(RequestId request, const std::string& origin, net::HttpRequest http_request);

    // Binguschat-Revalidation-Due starts revalidation; identity_revalidation_required starts it at
    // once (recovery); invalid_session and member_banned end the session.
    void observe_guild_response(const std::string& origin, const net::HttpResult& result);

    // Ends the flow with its failure event.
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

    // Requests in flight on the guild-call path, with the origin whose session they use.
    std::unordered_map<std::uint64_t, std::string> guild_requests_;
    std::optional<storage::IdSessionRecord> id_session_;

    // Whose guilds these are; kept when the ID session ends.
    std::optional<storage::AccountOwner> owner_;

    // By canonical origin.
    std::unordered_map<std::string, storage::GuildRecord> guilds_;

    std::unordered_map<std::string, Upkeep> upkeep_;
    std::unordered_map<std::string, Polling> polls_;
    std::unordered_map<std::string, Live> live_;

    // The connection last published per guild.
    std::unordered_map<std::string, GuildConnection> connections_;

    OutgoingQueue unsent_;

    // Open views of channels.
    std::map<ViewKey, Window> windows_;


    // Public profiles fetched in the last minute, and the requests waiting for those on their way.
    std::map<ProfileKey, CachedProfile> profiles_;
    std::map<ProfileKey, std::vector<RequestId>> profile_waiting_;

    // Where attachments and avatars are downloaded.
    std::optional<std::filesystem::path> cache_directory_;

    // Socket traffic is recorded here when the UI asked for a debug log.
    std::shared_ptr<DebugLog> debug_;
    DownloadQueue downloads_;

    // Events that arrived on a socket while its guild's state was loading; applied after the load.
    std::unordered_map<std::string, std::vector<net::guild_api::EventFrame>> buffered_;
    std::uint64_t next_generation_ = 1;

    // Published guild state by origin; never modified once published.
    std::unordered_map<std::string, std::shared_ptr<const GuildState>> states_;

    // Origins whose state changed since it was written, with when it is written.
    std::unordered_map<std::string, WallTime> unsaved_states_;
    std::unordered_set<std::string> loading_;
    std::unordered_set<std::string> reload_;
    KeepAlive keep_alive_;
    std::function<WallTime()> wall_clock_;
    std::mt19937_64 random_;

    // Voice. The engine starts with the first voice command, and applies the settings then.
    std::shared_ptr<VideoHub> video_;
    std::unique_ptr<VoiceEngine> engine_;
    std::optional<VoiceCall> voice_;
    VoiceSettings voice_settings_;
    SetVoiceProcessing voice_processing_;
    // The request of the running microphone check, which its failures answer.
    std::optional<RequestId> check_request_;
    bool voice_muted_ = false;
    bool voice_deafened_ = false;
    std::unordered_map<std::string, float> screen_volumes_;

    // Device commands by request, and the newest selection of each kind.
    std::unordered_map<std::uint64_t, DeviceRequest> device_requests_;
    std::array<std::optional<RequestId>, 2> selecting_;

    // Whether the engine has answered for each kind's devices, with a list or an error: calls wait for both.
    std::array<bool, 2> devices_loaded_ = { false, false };

    bool preload_audio_ = false;
    std::vector<std::string> speaking_;
    float voice_level_ = 0;
    bool voice_self_in_flight_ = false;
    bool voice_self_dirty_ = false;
    int voice_self_attempts_ = 0;
    std::optional<WallTime> voice_self_retry_at_;

    // By origin: only for active guilds. Frames that arrive while the list loads wait for it.
    LiveList<std::vector<VoiceState>, net::guild_api::VoiceStateData> voice_states_;

    // Reporting presence, by origin. Unset until the UI sets a status.
    struct PresenceReport {
        std::optional<WallTime> next_attempt;
        std::optional<PresenceStatus> reported;
        bool in_flight = false;
        bool dirty = false;
        int failures = 0;
    };

    std::optional<PresenceStatus> presence_;
    std::unordered_map<std::string, PresenceReport> presence_reports_;

    // Who is online, by origin: only for active guilds, like voice states.
    LiveList<std::vector<MemberPresence>, net::guild_api::PresenceData> presences_;

    // Who is typing, by origin and channel: each member with when it expires, in the order they
    // started. Only for active guilds.
    struct Typist {
        std::string member_id;
        WallTime expires;
    };

    std::unordered_map<std::string, std::unordered_map<std::string, std::vector<Typist>>> typing_;

    // When the user's typing was last reported, by origin and channel.
    std::map<std::pair<std::string, std::string>, WallTime> typing_reported_;

    // Internal request IDs have the top bit set, so they never collide with the UI's.
    std::uint64_t next_internal_ = std::uint64_t { 1 } << 63;

    // When storage is next asked to sweep the cache directory.
    WallTime next_cache_sweep_;

    std::uint64_t handled_ = 0;
};

} // namespace binguschat::core::detail
