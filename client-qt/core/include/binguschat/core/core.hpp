// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/debug.hpp"
#include "binguschat/core/guild_state.hpp"
#include "binguschat/core/ids.hpp"
#include "binguschat/core/messages.hpp"
#include "binguschat/core/queue.hpp"
#include "binguschat/core/time.hpp"
#include "binguschat/core/video.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace binguschat::core {

// Why a command failed. `code` is the server's stable error code for SERVER failures (for example
// "invalid_credentials"), and a short fixed word otherwise; `message` is for people.
enum class FailureKind {
    // The command's input was rejected before contacting anything.
    INVALID_INPUT,
    NOT_SIGNED_IN,
    // The server could not be reached, or the connection broke.
    NETWORK,
    TLS,
    TIMEOUT,
    SERVER,
    // The server's answer broke the protocol: unexpected shape, wrong origin, a discovery chain.
    PROTOCOL,
    DECLINED,
    // A session passed a deadline while the client was not running or could not renew it.
    EXPIRED,
};

struct Failure {
    FailureKind kind = FailureKind::NETWORK;
    std::string code;
    std::string message;

    // How long the server asked to wait before trying again (slowmode, rate limits, busy).
    std::optional<std::chrono::seconds> retry_after = std::nullopt;
};

// The signed-in ID account, as the ID server last described it (`GET /api/v1/me`).
struct Account {
    std::string id;
    std::string issuer;
    std::string username;
    std::string display_name;
    bool email_verified = false;

    // The public profile: up to 300 characters of bio, the avatar's public URL on the ID server
    // (a 500×500 WebP), and a version raised by every public change.
    std::string bio = { };
    std::optional<std::string> avatar = std::nullopt;
    std::int64_t profile_version = 0;

    // Private: the verified address (or the one awaiting verification; empty for an account
    // without one), and whether the account still waits for its first verification.
    std::string email = { };
    bool activation_pending = false;

    // The avatar downloaded on this device (Config::cache_directory), once it is there. Unset
    // without an avatar, without a cache directory, or until the download finishes.
    std::optional<std::filesystem::path> avatar_file = std::nullopt;
};

// One of the account's ID sessions, as the ID server lists them. No secrets.
struct IdSessionInfo {
    std::string id;
    WallTime created_at;
    WallTime last_activity_at;
    WallTime expires_at;
    bool current = false;
};

// A guild this client holds a session with, under its canonical origin.
struct Guild {
    std::string id;
    std::string origin;
    std::string member_id;
    WallTime idle_expires_at;
    WallTime identity_revalidate_at;
    WallTime identity_hard_expires_at;
    bool revalidation_due = false;
};

// One app setting. Keys and values are the UI's to define; the core only stores them.
struct Setting {
    std::string key;
    std::string value;
};

// Commands: what a UI asks the core to do. Plain values, moved into the core.
struct Ping {
    RequestId request;
    std::string text;
};

// Signs in to an ID server with a username or verified email. `issuer` is what the user typed;
// the core normalizes it to a canonical origin. Answered by SignedIn or SignInFailed.
struct SignIn {
    RequestId request;
    std::string issuer;
    std::string login;
    std::string password;
};

// Connects to a guild for the first time, joining it if needed (with an invite when the guild
// requires one). Needs a signed-in ID account. May ask ConfirmOriginChange first; answered by
// GuildJoined or GuildJoinFailed.
struct JoinGuild {
    RequestId request;
    std::string origin;
    std::optional<std::string> invite;
};

// The user's answer to ConfirmOriginChange for the same request.
struct AnswerOriginChange {
    RequestId request;
    bool accept = false;
};

// Loads the guild's state again (snapshot and members). Guilds also load on their own after
// joining and at startup. Answered by GuildStateChanged or GuildLoadFailed.
struct RefreshGuild {
    RequestId request;
    std::string origin;
};

// Refreshes the account from the ID server unless that happened in the last few minutes, as the UI
// asks when the window is activated. Answered by AccountUpdated when anything changed.
struct RefreshAccount {
    RequestId request;
};

// Stores a setting, replacing any earlier value. No reply.
struct SetSetting {
    RequestId request;
    Setting setting;
};

// The user is looking at this guild. Send it when the guild is opened and again every few minutes
// while it stays on screen. The guild becomes active: it gets a live event socket, which closes
// once no ViewGuild arrived for 10 minutes; at most 3 guilds are active, and activating another
// deactivates the least recently viewed. Viewing also ranks the guild for background polling
// (client spec §6). No reply.
struct ViewGuild {
    RequestId request;
    std::string origin;
};

// Opens a view of a channel: loads its latest messages and keeps them current while the guild is
// active. Each view has its own window of history, so tabs on one channel do not move each other; the
// UI picks the view's ID, and an ID that is already open reloads that view. Answered by
// ChannelMessagesChanged or ChannelMessagesFailed.
struct OpenChannel {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
};

// Forgets a view's messages. No reply.
struct CloseChannel {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
};

// Loads the page of history before the first message of an open view. Answered by
// ChannelMessagesChanged or ChannelMessagesFailed.
struct LoadOlderMessages {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
};

// Loads the page of history after the last message of an open view that has newer history.
// Answered by ChannelMessagesChanged or ChannelMessagesFailed.
struct LoadNewerMessages {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
};

// Replaces an open view's history with the page that ends at the message with this cursor, which
// has newer history after it (as LoadNewerMessages pages in), to show a message far from the latest.
// Pages still on their way for the window it replaces are dropped. Answered by ChannelMessagesChanged
// or ChannelMessagesFailed.
struct LoadMessagesAround {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
    std::string cursor;
};

// Sends a message. It is queued and saved at once (MessageQueued), sent in order with the channel's
// other unsent messages, and retried on its own after transient failures. It ends as MessageSent,
// or as MessageSendFailed after a refusal or too many failed attempts; failed messages stay until
// RetryMessage or DiscardMessage.
struct SendMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;

    // May be empty when files are attached.
    std::string content;

    // Up to 10 files, uploaded before the message is sent; their names are the files' own.
    std::vector<std::filesystem::path> files = { };

    // In the same channel.
    std::optional<std::string> reply_to_id = { };
};

// Sends a failed message again, with fresh automatic attempts. No reply beyond the send's own events.
struct RetryMessage {
    RequestId request;
    std::string client_message_id;
};

// Forgets an unsent message (failed, or still waiting). No reply.
struct DiscardMessage {
    RequestId request;
    std::string client_message_id;
};

// Edits one of the user's own messages; `expected_revision` is the revision the user edited.
// Answered by MessageActionDone or MessageActionFailed ("revision_conflict" if it changed meanwhile).
struct EditMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::string message_id;
    std::string content;
    int expected_revision = 0;
};

// Deletes a message (the user's own, or anyone's with manage_messages). Answered by
// MessageActionDone or MessageActionFailed.
struct DeleteMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::string message_id;
};

// Adds the user's reaction with one emoji to a message, or removes it. The open channel shows it at
// once, and goes back if the guild refuses. Answered by MessageActionDone or MessageActionFailed.
struct ReactToMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::string message_id;
    std::string emoji;
    bool add = true;
};

// Pins a member's message in its channel, or unpins it; needs manage_messages there. Pinning writes a
// pin entry into the channel. Answered by MessageActionDone or MessageActionFailed; open pin lists
// hear of it through PinsChanged.
struct PinMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::string message_id;
    bool pin = true;
};

// One page of a channel's pins, newest first; `before` is the cursor of the last pin of the previous
// page. Pins are fetched only when asked for, and never kept. Answered by PinsListed or PinsFailed.
struct ListPins {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::optional<std::string> before;
};

// Downloads an attachment into the cache directory (Config::cache_directory) with the guild
// session, which attachments need: nothing is public. Answered by AttachmentReady (at once when this
// run of the core already fetched it) or AttachmentFailed.
struct FetchAttachment {
    RequestId request;
    std::string origin;
    std::string attachment_id;
};

// Saves what the user typed in a channel; empty content removes the draft. No reply. Drafts come
// back in Restored.
struct SaveDraft {
    RequestId request;
    Draft draft;
};

// Downloads a member's avatar, a public picture on their ID server (`issuer`), into the cache
// directory: only from the issuer's own /avatars/ path. Answered by AvatarReady (at once when this
// run already has it) or AvatarFailed. A few download at a time; the rest wait their turn.
// Core::cached_avatar finds pictures earlier runs downloaded without asking.
struct FetchAvatar {
    RequestId request;
    std::string issuer;
    std::string url;
};

// Asks a user's own ID server (`issuer`, a canonical origin) for their public profile, by the
// account ID guilds call `subject`. Nothing identifying the signed-in user is sent. Answered by
// ProfileFetched or ProfileFetchFailed. Answers are kept for 60 seconds, and requests for the same
// profile that overlap share one exchange.
struct FetchProfile {
    RequestId request;
    std::string issuer;
    std::string subject;
};

// Account commands (client spec §9, settings). Each is answered by AccountActionDone or
// AccountActionFailed; changes to the account also come as AccountUpdated.

// Ends this device's sign-in: the ID session and every guild session are revoked (best effort, in
// the background), and this account's guilds, cached history, unsent messages and drafts are
// forgotten. Answered by SignedOut with `requested` set, at once, whether or not the servers
// could be reached.
struct SignOut {
    RequestId request;
};

// Changes the public profile; unset fields stay as they are. A display name needs visible text
// (at most 64 characters); an empty bio clears it (at most 300).
struct UpdateProfile {
    RequestId request;
    std::optional<std::string> display_name = std::nullopt;
    std::optional<std::string> bio = std::nullopt;
};

// Replaces the avatar with a square PNG, JPEG or WebP image of at most 5 MiB and 16 megapixels;
// the ID server stores it as a 500×500 WebP.
struct SetAvatar {
    RequestId request;
    std::string image;

    // "image/png", "image/jpeg" or "image/webp".
    std::string content_type;
};

struct RemoveAvatar {
    RequestId request;
};

// 2–32 characters from a–z, 0–9 and _, at most once every 30 days. Needs the password.
struct ChangeUsername {
    RequestId request;
    std::string username;
    std::string password;
};

// Sends a confirmation link to the new address; the current one stays until it is confirmed
// (AccountActionDone::verification_email_sent says whether the mail went out).
struct ChangeEmail {
    RequestId request;
    std::string email;
    std::string password;
};

// Changes the password. The ID server ends every ID session, this one included: after
// AccountActionDone (with the new recovery code) comes SignedOut, and the user signs in again with
// the new password. Guild sessions stay.
struct ChangePassword {
    RequestId request;
    std::string current_password;
    std::string new_password;
};

// Replaces the recovery code; AccountActionDone carries the new one. Sessions stay.
struct RegenerateRecoveryCode {
    RequestId request;
    std::string password;
};

// Answered by IdSessionsListed or AccountActionFailed.
struct ListIdSessions {
    RequestId request;
};

// Ends one of the account's ID sessions. Ending this device's own works like SignOut.
struct RevokeIdSession {
    RequestId request;
    std::string session_id;
};

// Ends every ID session of the account, on every device, then signs out here like SignOut.
struct SignOutEverywhere {
    RequestId request;
    std::string password;
};

// Deletes the account for good, then signs out here like SignOut. Guilds keep the member's
// messages under the deleted identity.
struct DeleteAccount {
    RequestId request;
    std::string password;
};

// Guild management, for members with the matching permission (guild spec §7). Each answers with
// GuildActionDone or GuildActionFailed. Changes to the guild, its channels, roles and members also
// load the guild again, so a new GuildStateChanged follows.
namespace manage {

    struct UpdateGuild {
        std::optional<std::string> name;

        // "open", "invite_only" or "closed".
        std::optional<std::string> membership_mode;
    };

    struct CreateChannel {
        std::string name;
        std::string topic;
        int slowmode_seconds = 0;

        // "text" or "voice"; a voice channel needs a guild with voice enabled.
        std::string type = "text";
    };

    // Empty fields stay as they are; an empty topic removes it.
    struct UpdateChannel {
        std::string channel_id;
        std::optional<std::string> name;
        std::optional<std::string> topic;
        std::optional<int> position;
        std::optional<int> slowmode_seconds;
    };

    struct DeleteChannel {
        std::string channel_id;
    };

    // An override with no values removes it.
    struct SetChannelOverride {
        std::string channel_id;
        ChannelOverride value;
    };

    // New roles start just above everyone.
    struct CreateRole {
        std::string name;
        int color = 0;
        GuildPermissions permissions;
    };

    // Positions count from 1 (just above everyone) to the number of custom roles.
    struct UpdateRole {
        std::string role_id;
        std::optional<std::string> name;
        std::optional<int> color;
        std::optional<int> position;
        std::optional<GuildPermissions> permissions;
    };

    struct DeleteRole {
        std::string role_id;
    };

    struct SetMemberRoles {
        std::string member_id;
        std::vector<std::string> role_ids;
    };

    struct KickMember {
        std::string member_id;
    };

    struct BanMember {
        std::string member_id;
        std::optional<std::string> reason;
    };

    struct UnbanMember {
        std::string member_id;
    };

    struct ListBans { };

    struct ListInvites { };

    struct CreateInvite {
        int max_uses = 1;
        std::chrono::seconds expires_in { 7 * 24 * 3600 };
    };

    struct RevokeInvite {
        std::string invite_id;
    };

    // Newest first; `before` is the last entry ID already seen.
    struct ListAudit {
        std::optional<std::string> before;
    };

    // Needs moderate_voice and a higher rank than the member, who must be in that voice channel. The
    // change comes back as a voice state, so the guild is not loaded again.
    struct ServerMuteVoice {
        std::string channel_id;
        std::string member_id;
        bool muted = false;
    };

    struct DisconnectVoice {
        std::string channel_id;
        std::string member_id;
    };

} // namespace manage

using GuildAction = std::variant<manage::UpdateGuild, manage::CreateChannel, manage::UpdateChannel, manage::DeleteChannel,
    manage::SetChannelOverride, manage::CreateRole, manage::UpdateRole, manage::DeleteRole, manage::SetMemberRoles, manage::KickMember,
    manage::BanMember, manage::UnbanMember, manage::ListBans, manage::ListInvites, manage::CreateInvite, manage::RevokeInvite,
    manage::ListAudit, manage::ServerMuteVoice, manage::DisconnectVoice>;

struct ManageGuild {
    RequestId request;
    std::string origin;
    GuildAction action;
};

// Leaves a guild. Answered by GuildLeft, after which the guild is forgotten on this device, or by
// GuildLeaveFailed, which forgets nothing. The owner cannot leave.
struct LeaveGuild {
    RequestId request;
    std::string origin;
};

enum class SearchHas {
    ATTACHMENT,
    IMAGE,
};

// Searches the messages of the channels the user can read in a guild. Answered by MessagesFound or
// MessagesFailed; results are not kept, and open channels are not touched. Member and channel IDs
// are the guild's; `before` is the cursor of the last result of the previous page.
struct SearchMessages {
    RequestId request;
    std::string origin;
    std::string text;
    std::vector<std::string> author_ids;
    std::vector<std::string> channel_ids;
    std::vector<std::string> mentions;
    std::optional<SearchHas> has;
    std::optional<WallTime> from;
    std::optional<WallTime> until;
    std::optional<std::string> before;
};

// Voice (client spec §6, voice). One call at a time across all guilds; the commands below answer
// with VoiceFailed, or with state changes (VoiceConnectionChanged and the rest) as the call goes on.
// A build without the voice engine answers every one of them with VoiceFailed "voice_unsupported".

// Joins a voice channel with the guild session, leaving the current call first, in any guild.
// Progress comes as VoiceConnectionChanged; VoiceFailed says why joining stopped.
struct JoinVoice {
    RequestId request;
    std::string origin;
    std::string channel_id;
};

// Leaves the current call. No reply beyond VoiceConnectionChanged.
struct LeaveVoice {
    RequestId request;
};

// Mutes the microphone. No reply; the state is reported to the guild while in a call.
struct SetVoiceMuted {
    RequestId request;
    bool muted = false;
};

// Stops playing the others, and mutes too, as long as it lasts. No reply.
struct SetVoiceDeafened {
    RequestId request;
    bool deafened = false;
};

// The status reported to every guild (client spec §6, presence), renewed while it lasts. Nothing is
// reported before the first one, so a user who chose INVISIBLE never shows online. OFFLINE stops
// reporting and tells the guilds at once. No reply.
struct SetPresence {
    RequestId request;
    PresenceStatus status = PresenceStatus::ONLINE;
};

// The user is typing in a channel. Send it as they type: the core tells the guild at most every
// 8 seconds, and again at once after a message is sent there. No reply.
struct SendTyping {
    RequestId request;
    std::string origin;
    std::string channel_id;
};

enum class AudioKind {
    INPUT,
    OUTPUT,
};

// Turns the camera on or off in the current call. The choice lasts for the call: it is published
// again after reconnects, and ends when the call does. The UI then pushes frames into
// Core::camera_input(). Progress comes as LocalVideoChanged; VoiceFailed says why it stopped
// (not_in_call, missing_permission, publish_failed). `width`, `height` and `fps` are the largest
// layer sent.
struct SetCamera {
    RequestId request;
    bool enabled = false;
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    std::uint32_t fps = 30;
};

// Shares the screen in the current call, or stops, like SetCamera; the UI pushes frames into
// Core::screen_input(). Needs the channel's stream permission. `max_height` scales larger frames
// down (0 keeps the screen's size); `kbps` is the bitrate (automatic_screen_kbps for the usual one);
// `motion` keeps the frame rate rather than the sharpness when the encoder or network cannot keep up.
// With `audio`, what other applications play goes too: those in `apps` (keys from
// ShareableAppsChanged), or every one but this app with `all_apps`. When it cannot be sent the screen
// goes on without it, and VoiceFailed "screen_audio_failed" carries this request. Linux only so far.
struct SetScreen {
    RequestId request;
    bool enabled = false;
    std::uint32_t max_height = 1080;
    std::uint32_t fps = 30;
    std::uint32_t kbps = 5000;
    bool motion = false;
    bool audio = false;
    bool all_apps = false;
    std::vector<std::string> apps;
    std::uint32_t audio_kbps = 128;
};

// While watching, ShareableAppsChanged lists the applications playing sound, at once and on every
// change. Ends with the call.
struct WatchShareableApps {
    RequestId request;
    bool watching = false;
};

// Receives a member's camera or screen in the current call for one view (a tile), now or once it
// is published. Views of the same track share one subscription at the highest quality any of them
// asks for; watching again changes the view's quality. Frames go to Core::video_feed. At most
// MAX_WATCHED_VIDEOS tracks are received at once; beyond that VoiceFailed "too_many_videos". Ends
// with the call.
struct WatchVideo {
    RequestId request;
    std::uint64_t view = 0;
    std::string member_id;
    VideoSource source = VideoSource::CAMERA;
    VideoQuality quality = VideoQuality::LOW;
};

inline constexpr std::size_t MAX_WATCHED_VIDEOS = 10;

// The volume of a member's screen audio, which plays only while their screen is watched: 0 silences
// it, 1 leaves it as sent, MAX_SCREEN_VOLUME doubles it. Kept for later calls. No reply unless the
// input is invalid.
struct SetScreenVolume {
    RequestId request;
    std::string member_id;
    float volume = 1;
};

inline constexpr float MAX_SCREEN_VOLUME = 2;

struct UnwatchVideo {
    RequestId request;
    std::uint64_t view = 0;
    std::string member_id;
    VideoSource source = VideoSource::CAMERA;
};

// Asks for the audio devices of a kind. Answered by AudioDevicesListed or VoiceFailed.
struct ListAudioDevices {
    RequestId request;
    AudioKind kind = AudioKind::INPUT;
};

// Uses the device with this exact name, now if a call is running, and from then on: names, not
// indexes, identify devices across runs. Answered by AudioDevicesListed, or VoiceFailed (and nothing
// is remembered) when the device cannot be used.
struct SelectAudioDevice {
    RequestId request;
    AudioKind kind = AudioKind::INPUT;
    std::string name;
};

enum class NoiseSuppression {
    OFF,
    // Noise is kept 15 dB down instead of removed: more natural on hard noise.
    LOW,
    HIGH,
};

// How the microphone is cleaned up before it is sent, now and in later calls. The core keeps it in
// memory only: the UI stores its choice and sends it again at startup. Noise suppression is RNNoise.
// The input sensitivity sends only speech (`automatic_sensitivity`), or only sound at or above
// `sensitivity_db` (dBFS, -100 to 0; -100 sends everything). No reply.
struct SetVoiceProcessing {
    RequestId request;
    NoiseSuppression noise_suppression = NoiseSuppression::HIGH;
    bool automatic_sensitivity = true;
    float sensitivity_db = -50;
};

enum class MicrophoneCheck {
    OFF,
    METER,
    // Also plays the microphone back as a call would send it, with echo cancellation off: meant for
    // headphones.
    LISTEN,
};

// Opens the microphone, even outside a call, and sends MicrophoneLevel every 50 ms until OFF.
// LISTEN is refused during a call ("in_call"). Failures are VoiceFailed with this request.
struct CheckMicrophone {
    RequestId request;
    MicrophoneCheck mode = MicrophoneCheck::OFF;
};

using Command = std::variant<Ping, SignIn, JoinGuild, AnswerOriginChange, RefreshGuild, RefreshAccount, SetSetting, ViewGuild, OpenChannel,
    CloseChannel, LoadOlderMessages, LoadNewerMessages, LoadMessagesAround, SendMessage, RetryMessage, DiscardMessage, EditMessage, DeleteMessage, ReactToMessage, PinMessage, ListPins, SaveDraft,
    FetchAttachment,     SignOut, UpdateProfile, SetAvatar, RemoveAvatar, ChangeUsername, ChangeEmail, ChangePassword, RegenerateRecoveryCode, ListIdSessions,
    RevokeIdSession, SignOutEverywhere, DeleteAccount, FetchAvatar, FetchProfile, ManageGuild, LeaveGuild, SearchMessages, JoinVoice, LeaveVoice,
    SetVoiceMuted, SetVoiceDeafened, ListAudioDevices, SelectAudioDevice, SetPresence, SendTyping, SetCamera, SetScreen, WatchShareableApps, WatchVideo, UnwatchVideo, SetScreenVolume, SetVoiceProcessing, CheckMicrophone>;

// Events: what the core tells the UI. Plain values, drained on the UI thread.
struct Pong {
    RequestId request;
    std::string text;
    std::uint64_t handled = 0;
};

// The outbox was full and this many events were dropped: the UI must reload its state.
struct EventsDropped {
    std::size_t count = 0;
};

// Always the first event: what the database had at startup. Secrets are never included.
struct Restored {
    std::optional<Account> account;
    std::vector<Guild> guilds;
    std::vector<Setting> settings;

    // Unsent messages, oldest first: those still SENDING are sent again now.
    std::vector<PendingMessage> pending;
    std::vector<Draft> drafts;

    // Guild states saved on this device, marked cached until each guild's own loads (announced by
    // GuildStateChanged, or GuildLoadFailed if it could not).
    std::vector<std::shared_ptr<const GuildState>> states;
};

// The database could not be opened or written. The core keeps working from memory; changes since
// the failure may not survive a restart.
struct StorageFailed {
    std::string message;
};

struct SignedIn {
    RequestId request;
    Account account;
    WallTime session_expires_at;
};

struct SignInFailed {
    RequestId request;
    Failure failure;
};

// The guild at `from` says its canonical origin is `to`. The core waits for AnswerOriginChange;
// the UI should show both origins and ask whether to continue to `to`.
struct ConfirmOriginChange {
    RequestId request;
    std::string from;
    std::string to;
};

struct GuildJoined {
    RequestId request;
    Guild guild;
};

struct GuildJoinFailed {
    RequestId request;
    Failure failure;
};

// The account changed: the daily keep-alive, a settings change, or its avatar finished
// downloading. The account as it is now, and when the ID session expires.
struct AccountUpdated {
    Account account;
    WallTime session_expires_at;
};

// The ID session ended. Without `requested`, it expired or the server stopped accepting it (a
// password change ends it too): guild sessions are kept, and revalidating them needs signing in
// again. With `requested`, the user signed out (SignOut, SignOutEverywhere, DeleteAccount, or
// revoking this session): this account's guilds and data on the device are gone.
struct SignedOut {
    Failure reason;
    bool requested = false;
};

struct AvatarReady {
    RequestId request;
    std::string url;
    std::filesystem::path path;
};

struct AvatarFailed {
    RequestId request;
    std::string url;
    Failure failure;
};

// A user's public profile, as their own ID server publishes it. The avatar is unset unless it is a
// picture on that server's /avatars/ path.
struct PublicProfile {
    std::string username;
    std::string display_name;
    std::string bio;
    std::optional<std::string> avatar;
    std::int64_t profile_version = 0;
};

struct ProfileFetched {
    RequestId request;
    std::string issuer;
    std::string subject;
    PublicProfile profile;
};

struct ProfileFetchFailed {
    RequestId request;
    std::string issuer;
    std::string subject;
    Failure failure;
};

struct AccountActionDone {
    RequestId request;

    // ChangePassword and RegenerateRecoveryCode: the new recovery code, shown once.
    std::optional<std::string> recovery_code = std::nullopt;

    // ChangeEmail: whether the confirmation mail was handed to the mail server.
    bool verification_email_sent = false;
};

struct AccountActionFailed {
    RequestId request;
    Failure failure;
};

// The account's ID sessions, most recently active first.
struct IdSessionsListed {
    RequestId request;
    std::vector<IdSessionInfo> sessions;
};

// A guild session was renewed or revalidated: new deadlines.
struct GuildUpdated {
    Guild guild;
};

// A guild session can no longer be used (revoked, banned, expired, untrusted issuer) and was
// removed. Joining again needs JoinGuild.
struct GuildSessionLost {
    std::string origin;
    Failure reason;
};

// A guild's state was loaded. The state is immutable and safe to keep; later changes arrive as new
// GuildStateChanged events.
struct GuildStateChanged {
    std::string origin;
    std::shared_ptr<const GuildState> state;
};

struct GuildLoadFailed {
    std::string origin;
    Failure failure;
};

// Whether a guild can be reached: through its event socket while it is active, else through
// background polls.
enum class GuildConnection {
    // Connecting, with no answer yet.
    PENDING,
    CONNECTED,

    // The last attempt failed; it is retried on its own.
    DISCONNECTED,
};

// Sent for each guild when it is first known and whenever its connection changes.
struct GuildConnectionChanged {
    std::string origin;
    GuildConnection connection = GuildConnection::PENDING;
};

// An event that concerns the user, found by background polling: a mention of the user, or a change
// to the user's own membership. `data` is the guild's JSON for the resource as it is now ("null"
// when it no longer exists), for example the mentioning message.
struct GuildNotice {
    std::string cursor;
    std::string type;
    std::optional<std::string> channel_id;
    std::optional<std::string> resource_id;
    std::optional<int> revision;
    std::string data;

    // Message events: the message, read from `data` (unset when it no longer exists, or the guild
    // sent something that is not a message).
    std::optional<Message> message = std::nullopt;
};

struct ChannelActivity {
    std::string channel_id;
    std::uint64_t messages = 0;
};

// What background polling found in a guild since its previous poll: events that concern the user,
// in full, and only counts for everything else. Sent only when something happened. The guild's
// loaded state does not include these events; RefreshGuild loads it again.
struct GuildActivity {
    std::string origin;
    std::vector<GuildNotice> notices;

    // Every event the user may see, and new messages per channel the user may see.
    std::uint64_t events = 0;
    std::vector<ChannelActivity> channels;
};

// A live event from an active guild that its loaded state does not hold (for now, message events),
// in the order the guild sent it. Events the state does hold (members) arrive as GuildStateChanged;
// structural ones (channels, roles, guild settings) make the guild load its state again.
struct GuildLiveEvent {
    std::string origin;
    GuildNotice event;
};

// An open channel's messages changed: loaded, a page of history, a live event, a send.
struct ChannelMessagesChanged {
    std::shared_ptr<const ChannelMessages> messages;
};

struct ChannelMessagesFailed {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
    Failure failure;
};

// SendMessage was accepted and saved; `message.client_message_id` identifies it from now on.
struct MessageQueued {
    RequestId request;
    PendingMessage message;
};

struct MessageSent {
    std::string origin;
    std::string client_message_id;
    Message message;
};

// A queued message stopped being sent: the guild refused it, or automatic attempts ran out.
struct MessageSendFailed {
    PendingMessage message;
};

// The attachment's file, owner-only. Its contents never change.
struct AttachmentReady {
    RequestId request;
    std::string origin;
    std::string attachment_id;
    std::filesystem::path path;
};

struct AttachmentFailed {
    RequestId request;
    std::string attachment_id;
    Failure failure;
};

struct MessageActionDone {
    RequestId request;
};

struct MessageActionFailed {
    RequestId request;
    Failure failure;
};

struct Ban {
    std::string member_id;
    std::optional<std::string> username;
    std::optional<std::string> display_name;
    std::optional<std::string> reason;
    std::optional<std::string> created_by_member_id;
    WallTime created_at;
};

// A usable invite. Its code was shown only when it was created.
struct Invite {
    std::string id;
    std::optional<std::string> created_by_member_id;
    int remaining_uses = 0;
    WallTime created_at;
    WallTime expires_at;
};

struct CreatedInvite {
    std::string code;
    std::string id;
    int remaining_uses = 0;
    WallTime expires_at;
};

// Names are the current ones, empty when the member, role or channel is gone.
struct AuditEntry {
    std::string id;
    std::string action;
    std::optional<std::string> actor_member_id;
    std::optional<std::string> actor_name;
    std::optional<std::string> target_member_id;
    std::optional<std::string> target_member_name;
    std::optional<std::string> target_role_id;
    std::optional<std::string> target_role_name;
    std::optional<std::string> target_channel_id;
    std::optional<std::string> target_channel_name;
    WallTime created_at;
};

struct AuditPage {
    std::vector<AuditEntry> entries;
    bool more = false;
};

// What a created channel or role was given.
struct CreatedId {
    std::string id;
};

using GuildActionResult = std::variant<std::monostate, CreatedId, std::vector<Ban>, std::vector<Invite>, CreatedInvite, AuditPage>;

struct GuildActionDone {
    RequestId request;
    std::string origin;
    GuildActionResult result;
};

struct GuildActionFailed {
    RequestId request;
    std::string origin;
    Failure failure;
};

struct GuildLeft {
    RequestId request;
    std::string origin;
};

struct GuildLeaveFailed {
    RequestId request;
    std::string origin;
    Failure failure;
};

// One page of search results, newest first. `more` is set when the page was full, so older results
// may follow.
struct MessagesFound {
    RequestId request;
    std::string origin;
    std::vector<Message> messages;
    bool more = false;
};

struct MessagesFailed {
    RequestId request;
    std::string origin;
    Failure failure;
};

// One page of a channel's pins, newest first. `more` is set when the page was full, so older pins
// may follow.
struct PinsListed {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::vector<Pin> pins;
    bool more = false;
};

struct PinsFailed {
    RequestId request;
    std::string origin;
    std::string channel_id;
    Failure failure;
};

// A live change to a channel's pins, from an active guild: `pin` is set when a message was pinned;
// `edited` when a message that may be pinned was edited; neither when one was unpinned or deleted.
struct PinsChanged {
    std::string origin;
    std::string channel_id;
    std::string message_id;
    std::optional<Pin> pin;
    std::optional<Message> edited;
};

enum class VoiceConnection {
    CONNECTING,
    CONNECTED,

    // The connection dropped and is being restored, or a new token is being fetched.
    RECONNECTING,
    DISCONNECTED,
};

// The call's state, for the guild and channel of the current JoinVoice. `reason` is empty except
// when disconnected: "client" (the user left, or joined another channel), "connect_failed",
// "connection_lost", "duplicate_identity" (joined from another device), "participant_removed" (a
// moderator disconnected the user, or the guild ended the call), "room_deleted", "server_shutdown",
// "guild_session_ended", "signed_out", or the server's error code when the guild refused the join.
// Only connection_lost is retried, once, with a fresh token.
struct VoiceConnectionChanged {
    std::string origin;
    std::string channel_id;
    VoiceConnection state = VoiceConnection::DISCONNECTED;
    std::string reason;
};

// Who is in which voice channel of a guild: every state, for the channels the user can view. Sent
// for active guilds only (loaded when the socket is ready, kept current by its voice frames and
// loaded again after permission changes); empty when a guild stops being active.
struct VoiceStatesChanged {
    std::string origin;
    std::shared_ptr<const std::vector<VoiceState>> states;
};

// Who in a guild is online, idle or on do not disturb; everyone else is offline. Sent for active
// guilds only (loaded when the socket is ready, kept current by its presence frames); empty and
// not active when a guild stops being active.
struct PresencesChanged {
    std::string origin;
    std::shared_ptr<const std::vector<MemberPresence>> presences;
    bool active = true;
};

// Who else is typing in a channel of an active guild, in the order they started; empty once nobody
// is. Someone stops typing after 10 seconds without a new frame, or with their next message.
struct TypingChanged {
    std::string origin;
    std::string channel_id;
    std::vector<std::string> member_ids;
};

// Member IDs of those speaking in the call now; empty when nobody is.
struct VoiceSpeakers {
    std::vector<std::string> identities;
};

// The microphone's level, 0 to 1, in steps of 0.02, sent only when it changes.
struct VoiceLevel {
    float level = 0;
};

// While the microphone is checked: the loudest level since the last one in dBFS (-100 to 0), after
// noise suppression, and whether the input sensitivity let it through.
struct MicrophoneLevel {
    float level_db = -100;
    bool open = false;
};

// The audio devices of a kind, by name, and the one in use if known. `request` is the one that asked
// (ListAudioDevices or SelectAudioDevice).
struct AudioDevicesListed {
    RequestId request;
    AudioKind kind = AudioKind::INPUT;
    std::vector<std::string> devices;
    std::optional<std::string> current;
};

// An application playing sound. `key` names it across its streams and processes; `icon` is a
// freedesktop icon name, or empty.
struct ShareableApp {
    std::string key;
    std::string name;
    std::string icon;
};

// Sorted by name, never this app; empty when they cannot be known.
struct ShareableAppsChanged {
    std::vector<ShareableApp> apps;
};

enum class LocalVideoState {
    OFF,

    // Wanted, and waiting for the call or the publish.
    STARTING,
    LIVE,
};

struct LocalVideoChanged {
    VideoSource source = VideoSource::CAMERA;
    LocalVideoState state = LocalVideoState::OFF;
};

// A camera or screen another member publishes in the call. `width` and `height` are what the
// sender publishes, 0 when unknown.
struct VideoTrack {
    std::string member_id;
    VideoSource source = VideoSource::CAMERA;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool muted = false;
    bool watched = false;
};

// Every video track of the others in the call, in the order they were published; empty when the
// call ends.
struct VideoTracksChanged {
    std::string origin;
    std::string channel_id;
    std::vector<VideoTrack> tracks;
};

// A voice command or the call failed. `code` is the server's code (voice_unavailable,
// missing_permission, channel_not_found, voice_channel_full, ...) or a fixed word (voice_unsupported,
// cancelled, connect_failed, audio_unavailable, device_not_found, ...). `request` is zero for
// failures no command asked for.
struct VoiceFailed {
    RequestId request;
    std::string code;
    std::string message;
};

using Event = std::variant<Pong, GuildStateChanged, GuildActivity, GuildLiveEvent, ChannelMessagesChanged, ChannelMessagesFailed,
    MessageQueued, MessageSent, MessageSendFailed, MessageActionDone, MessageActionFailed, AttachmentReady, AttachmentFailed, GuildLoadFailed, EventsDropped, Restored, StorageFailed, SignedIn, AccountUpdated, SignedOut, GuildUpdated,
    GuildSessionLost, SignInFailed, ConfirmOriginChange, GuildJoined, GuildJoinFailed, AccountActionDone, AccountActionFailed,
    IdSessionsListed, AvatarReady, AvatarFailed, ProfileFetched, ProfileFetchFailed, GuildConnectionChanged, GuildActionDone, GuildActionFailed, GuildLeft, GuildLeaveFailed, MessagesFound, MessagesFailed, PinsListed, PinsFailed, PinsChanged, VoiceConnectionChanged, VoiceStatesChanged,
    VoiceSpeakers, VoiceLevel, AudioDevicesListed, VoiceFailed, PresencesChanged, TypingChanged, LocalVideoChanged, VideoTracksChanged, ShareableAppsChanged, MicrophoneLevel>;

struct Config {
    std::size_t inbox_capacity = 1024;
    std::size_t outbox_capacity = 4096;

    // Accept http:// origins on loopback hosts. For tests against local fake servers only: real
    // servers require HTTPS origins.
    bool allow_loopback_http = false;

    // The database file, usually database_path(user_directories()). Without one the core keeps
    // everything in memory, which suits tests.
    std::optional<std::filesystem::path> database_path;

    // Where downloaded attachments go, usually user_directories().cache. Without one,
    // FetchAttachment fails.
    std::optional<std::filesystem::path> cache_directory;

    // Replaces the system clock for session deadlines. For tests only.
    std::function<WallTime()> wall_clock;

    // Keeps a log of commands, events and network traffic for a developer console
    // (Core::debug_entries). Secrets are redacted, but message contents are kept in memory. It
    // records only while Core::set_debug_recording(true) is in effect.
    bool debug_capture = false;

    // Starts the voice engine with the core and lists the audio devices once, so the first call and
    // the device settings find the audio already running. Off in tests, which have no audio.
    bool preload_audio = false;
};

// The core's whole interface (client spec §5). The core runs its own threads; the UI only submits
// commands and drains events, and never sees core state.
class Core {
public:
    // wake is called from a core thread when events become available, at most once per drain().
    // It must be thread-safe, must not block and must not call into the core.
    Core(Config config, std::function<void()> wake);
    ~Core();

    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;
    Core(Core&&) = delete;
    Core& operator=(Core&&) = delete;

    // Never blocks: fails with FULL when the core is overloaded, or CLOSED while it shuts down.
    [[nodiscard]] std::expected<void, QueueError> submit(Command command);

    // Returns every event since the last call. Call it on the UI thread after a wake.
    [[nodiscard]] std::vector<Event> drain();

    // A fresh request ID for a command. Thread-safe.
    [[nodiscard]] RequestId next_request_id() noexcept;

    // Where an avatar from `issuer` lives in the cache directory, if an earlier FetchAvatar (or
    // run) put it there. For the UI thread: it only looks at the disk.
    [[nodiscard]] std::optional<std::filesystem::path> cached_avatar(const std::string& issuer, const std::string& url) const;

    // Where the UI pushes camera frames while SetCamera is on. The same input for the core's
    // lifetime; thread-safe.
    [[nodiscard]] std::shared_ptr<VideoInput> camera_input() const;

    // Where the UI pushes screen frames while SetScreen is on, like camera_input().
    [[nodiscard]] std::shared_ptr<VideoInput> screen_input() const;

    // The newest frames of a member's camera or screen while it is watched. Asking again for a track
    // whose feed is still held returns that same feed. Thread-safe.
    [[nodiscard]] std::shared_ptr<VideoFeed> video_feed(const std::string& member_id, VideoSource source) const;

    // With Config::debug_capture: whether the log records. A console records only while it is open,
    // since the log holds copies of what passes (whole message lists among them); stopping forgets
    // what was recorded.
    void set_debug_recording(bool recording);

    // Debug entries with an ID above `after`, oldest first; empty without Config::debug_capture.
    // Thread-safe.
    [[nodiscard]] std::vector<DebugEntry> debug_entries(std::uint64_t after = 0) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace binguschat::core
