// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/debug.hpp"
#include "binguschat/core/guild_state.hpp"
#include "binguschat/core/ids.hpp"
#include "binguschat/core/media_stream.hpp"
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

    // The input the server refused, by its name in the request ("validation_failed").
    std::vector<std::string> fields = { };

    // What the code is about: the server's own issuer for "issuer_mismatch".
    std::string subject = { };

    // How long the server asked to wait before trying again (slowmode, rate limits, busy).
    std::optional<std::chrono::seconds> retry_after = std::nullopt;
};

// The client and the server speak different protocol versions; one of them must be updated.
[[nodiscard]] inline bool is_outdated(const Failure& failure)
{
    return failure.code == "client_outdated" || failure.code == "server_outdated";
}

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

struct IdSessionInfo {
    std::string id;
    WallTime created_at;
    WallTime last_activity_at;
    WallTime expires_at;
    bool current = false;
};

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

// Commands: what the UI asks the core to do.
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

// Answered by GuildStateChanged or GuildLoadFailed.
struct RefreshGuild {
    RequestId request;
    std::string origin;
};

// Refreshes the account from the ID server unless that happened in the last few minutes, as the UI
// asks when the window is activated. Answered by AccountUpdated when anything changed.
struct RefreshAccount {
    RequestId request;
};

// No reply.
struct SetSetting {
    RequestId request;
    Setting setting;
};

// Send when the guild is opened and again every few minutes while it stays on screen. The guild
// gets a live event socket, which closes after 10 minutes without ViewGuild; at most 3 guilds are
// active, the least recently viewed is dropped first. Also ranks background polling. No reply.
struct ViewGuild {
    RequestId request;
    std::string origin;
};

// Each view has its own window of history; the UI picks the view's ID, and reopening an open ID
// reloads it. Kept current while the guild is active. Answered by ChannelMessagesChanged or
// ChannelMessagesFailed.
struct OpenChannel {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
};

// No reply.
struct CloseChannel {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
};

// Answered by ChannelMessagesChanged or ChannelMessagesFailed.
struct LoadOlderMessages {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
};

// Answered by ChannelMessagesChanged or ChannelMessagesFailed.
struct LoadNewerMessages {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
};

// Replaces the view's history with the page ending at `cursor`; pages still in flight for the old
// window are dropped. Answered by ChannelMessagesChanged or ChannelMessagesFailed.
struct LoadMessagesAround {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;
    std::string cursor;
};

// Queued and saved at once (MessageQueued), sent in order per channel and retried after transient
// failures. Ends as MessageSent or MessageSendFailed; failed messages stay until RetryMessage or
// DiscardMessage.
struct SendMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;

    // May be empty when files are attached.
    std::string content;

    // Up to 10, uploaded before the message is sent.
    std::vector<std::filesystem::path> files = { };

    // In the same channel.
    std::optional<std::string> reply_to_id = { };

    // By the index of its file, for videos; empty paths for the others. One that is still being made
    // is used if it is there once its video is uploaded.
    std::vector<std::filesystem::path> thumbnails = { };
};

// Restarts automatic attempts. No reply beyond the send's own events.
struct RetryMessage {
    RequestId request;
    std::string client_message_id;
};

// No reply.
struct DiscardMessage {
    RequestId request;
    std::string client_message_id;
};

// `expected_revision` is the revision the user edited. Answered by MessageActionDone or
// MessageActionFailed ("revision_conflict" if it changed meanwhile).
struct EditMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::string message_id;
    std::string content;
    int expected_revision = 0;
};

// Answered by MessageActionDone or MessageActionFailed.
struct DeleteMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::string message_id;
};

// Shown at once and reverted if the guild refuses. Answered by MessageActionDone or
// MessageActionFailed.
struct ReactToMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::string message_id;
    std::string emoji;
    bool add = true;
};

// Needs manage_messages. Answered by MessageActionDone or MessageActionFailed; open pin lists hear
// of it through PinsChanged.
struct PinMessage {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::string message_id;
    bool pin = true;
};

// Newest first; `before` is the cursor of the last pin of the previous page. Pins are never cached.
// Answered by PinsListed or PinsFailed.
struct ListPins {
    RequestId request;
    std::string origin;
    std::string channel_id;
    std::optional<std::string> before;
};

// Downloads into Config::cache_directory with the guild session (attachments are never public).
// Answered by AttachmentReady or AttachmentFailed.
struct FetchAttachment {
    RequestId request;
    std::string origin;
    std::string attachment_id;

    // Attachment::hash: content already on this device is not downloaded again.
    std::optional<std::string> hash = { };

    // The video's thumbnail instead; `hash` is then its Attachment::thumbnail_hash.
    bool thumbnail = false;
};

// Empty content removes the draft. No reply; drafts come back in Restored.
struct SaveDraft {
    RequestId request;
    Draft draft;
};

// Only from the issuer's own /avatars/ path, into the cache directory. Answered by AvatarReady or
// AvatarFailed. Core::cached_avatar finds pictures earlier runs downloaded.
struct FetchAvatar {
    RequestId request;
    std::string issuer;
    std::string url;
};

// Downloads a guild's picture (GuildState::icon_hash) with the guild session, into Config::cache_directory.
// Answered by GuildIconReady or GuildIconFailed. Core::cached_guild_icon finds pictures earlier
// runs downloaded.
struct FetchGuildIcon {
    RequestId request;
    std::string origin;
    std::string hash;
};

// Downloads a custom emoji's image (Emoji::hash) with the guild session, into Config::cache_directory.
// Answered by GuildEmojiReady or GuildEmojiFailed. Core::cached_guild_emoji finds images earlier runs
// downloaded.
struct FetchGuildEmoji {
    RequestId request;
    std::string origin;
    std::string hash;
};

// Asks the user's own ID server (`issuer`, a canonical origin) by the account ID guilds call
// `subject`; nothing identifying the signed-in user is sent. Answered by ProfileFetched or
// ProfileFetchFailed. Answers are cached for 60 seconds.
struct FetchProfile {
    RequestId request;
    std::string issuer;
    std::string subject;
};

// Account commands (client spec §3). Each is answered by AccountActionDone or
// AccountActionFailed; changes to the account also come as AccountUpdated.

// Revokes the ID session and every guild session (best effort, in the background) and forgets this
// account's data on the device. Answered at once by SignedOut with `requested` set, whether or not
// the servers could be reached.
struct SignOut {
    RequestId request;
};

// Unset fields stay as they are. A display name needs visible text (at most 64 characters); an
// empty bio clears it (at most 300).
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

// The ID server ends every ID session, this one included: AccountActionDone (with the new recovery
// code) is followed by SignedOut. Guild sessions stay.
struct ChangePassword {
    RequestId request;
    std::string current_password;
    std::string new_password;
};

// AccountActionDone carries the new code. Sessions stay.
struct RegenerateRecoveryCode {
    RequestId request;
    std::string password;
};

// Answered by IdSessionsListed or AccountActionFailed.
struct ListIdSessions {
    RequestId request;
};

// Revoking this device's own session works like SignOut.
struct RevokeIdSession {
    RequestId request;
    std::string session_id;
};

// Then signs out here like SignOut.
struct SignOutEverywhere {
    RequestId request;
    std::string password;
};

// Then signs out here like SignOut. Guilds keep the member's messages under the deleted identity.
struct DeleteAccount {
    RequestId request;
    std::string password;
};

// Guild management (guild spec §6). Each answers with GuildActionDone or GuildActionFailed; changes
// to the guild, channels, roles or members also reload the guild, so a GuildStateChanged follows.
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

    // Replaces the guild's picture with a square PNG, JPEG or WebP image of at most 5 MiB and 16
    // megapixels; the guild stores it as a 500×500 WebP. Needs manage_guild.
    struct SetGuildIcon {
        std::string image;

        // "image/png", "image/jpeg" or "image/webp".
        std::string content_type;
    };

    struct RemoveGuildIcon { };

    // Adds a custom emoji from a PNG, JPEG, WebP or GIF image of at most 1 MiB; the guild stores it
    // as a WebP of at most 128×128, animated if the image was. `name` is 2 to 32 letters, digits or
    // underscores, unique in the guild. Needs manage_emojis.
    struct CreateEmoji {
        std::string name;
        std::string image;

        // "image/png", "image/jpeg", "image/webp" or "image/gif".
        std::string content_type;
    };

    struct RenameEmoji {
        std::string emoji_id;
        std::string name;
    };

    struct DeleteEmoji {
        std::string emoji_id;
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

using GuildAction = std::variant<manage::UpdateGuild, manage::SetGuildIcon, manage::RemoveGuildIcon, manage::CreateEmoji, manage::RenameEmoji, manage::DeleteEmoji, manage::CreateChannel, manage::UpdateChannel, manage::DeleteChannel,
    manage::SetChannelOverride, manage::CreateRole, manage::UpdateRole, manage::DeleteRole, manage::SetMemberRoles, manage::KickMember,
    manage::BanMember, manage::UnbanMember, manage::ListBans, manage::ListInvites, manage::CreateInvite, manage::RevokeInvite,
    manage::ListAudit, manage::ServerMuteVoice, manage::DisconnectVoice>;

struct ManageGuild {
    RequestId request;
    std::string origin;
    GuildAction action;
};

// Answered by GuildLeft, after which the guild is forgotten on this device, or GuildLeaveFailed. The
// owner cannot leave.
struct LeaveGuild {
    RequestId request;
    std::string origin;
};

enum class SearchHas {
    ATTACHMENT,
    IMAGE,
};

// Answered by MessagesFound or MessagesFailed; results are not cached. `before` is the cursor of the
// last result of the previous page.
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

// Voice (client spec §10). One call at a time across all guilds; the commands below answer with
// VoiceFailed or with state changes. Without the voice engine every one fails with "voice_unsupported".

// Leaves the current call first. Progress comes as VoiceConnectionChanged; VoiceFailed says why
// joining stopped.
struct JoinVoice {
    RequestId request;
    std::string origin;
    std::string channel_id;
};

// No reply beyond VoiceConnectionChanged.
struct LeaveVoice {
    RequestId request;
};

// No reply.
struct SetVoiceMuted {
    RequestId request;
    bool muted = false;
};

// Also mutes while it lasts. No reply.
struct SetVoiceDeafened {
    RequestId request;
    bool deafened = false;
};

// Reported to every guild. Nothing is reported before the first one, so a user who chose INVISIBLE
// never shows online. OFFLINE stops reporting and tells the guilds at once. No reply.
struct SetPresence {
    RequestId request;
    PresenceStatus status = PresenceStatus::ONLINE;
};

// Send on every keystroke: the core throttles it to once per 8 seconds, reset by a sent message.
// No reply.
struct SendTyping {
    RequestId request;
    std::string origin;
    std::string channel_id;
};

enum class AudioKind {
    INPUT,
    OUTPUT,
};

// How a camera or screen is sent. Larger frames are scaled down to fit `width` by `height` once
// upright, 0 for no limit; a camera without one is sent at 1280x720.
struct VideoOptions {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t fps = 30;

    // The screen only; 0 is automatic_screen_kbps.
    std::uint32_t kbps = 0;

    // The screen only: favours frame rate over sharpness under pressure.
    bool motion = false;

    bool operator==(const VideoOptions&) const = default;
};

// The applications shared with a screen: those in `apps` (keys from ShareableAppsChanged), or all
// but this one with `all_apps`.
struct ScreenAudio {
    bool all_apps = false;
    std::vector<std::string> apps;
    std::uint32_t kbps = 128;
};

// Turns the camera or the screen on with `video`, off without. It lasts for the call, republished
// after reconnects, and the UI pushes frames into Core::camera_input() or screen_input(). Progress
// comes as LocalVideoChanged; VoiceFailed says why it stopped. Sent again while on, it changes how
// the same video is sent without stopping it. If the sound asked for with a screen cannot be shared,
// the screen goes on without it and VoiceFailed "screen_audio_failed" carries this request.
struct SetVideo {
    RequestId request;
    VideoSource source = VideoSource::CAMERA;
    std::optional<VideoOptions> video;
    std::optional<ScreenAudio> audio;
};

// ShareableAppsChanged comes at once and on every change. Ends with the call.
struct WatchShareableApps {
    RequestId request;
    bool watching = false;
};

// One view (a tile) of a member's track, now or once it is published. Views of one track share a
// subscription at the highest quality any of them asks for. Frames go to Core::video_feed. Beyond
// MAX_WATCHED_VIDEOS tracks, VoiceFailed "too_many_videos". Ends with the call.
struct WatchVideo {
    RequestId request;
    std::uint64_t view = 0;
    std::string member_id;
    VideoSource source = VideoSource::CAMERA;
    VideoQuality quality = VideoQuality::LOW;
};

inline constexpr std::size_t MAX_WATCHED_VIDEOS = 10;

// Screen audio plays only while the screen is watched: 0 silences it, 1 leaves it as sent,
// MAX_SCREEN_VOLUME doubles it. Kept for later calls. No reply unless the input is invalid.
struct SetScreenVolume {
    RequestId request;
    std::string member_id;
    float volume = 1;
};

inline constexpr float MAX_SCREEN_VOLUME = 2;

// How loud one user's voice plays for this client, in percent, in every guild both share. 100 is
// as sent and the default (it removes what was kept); 0 silences it. Applies to a call in progress,
// and otherwise once the member is heard. No reply unless the input is invalid.
struct SetMemberVolume {
    RequestId request;
    std::string issuer;
    std::string subject;
    int percent = 100;
};

inline constexpr int DEFAULT_MEMBER_VOLUME = 100;
inline constexpr int MAX_MEMBER_VOLUME = 200;

// A volume kept for a user, other than the default.
struct MemberVolume {
    std::string issuer;
    std::string subject;
    int percent = DEFAULT_MEMBER_VOLUME;
};

struct UnwatchVideo {
    RequestId request;
    std::uint64_t view = 0;
    std::string member_id;
    VideoSource source = VideoSource::CAMERA;
};

// Answered by AudioDevicesListed or VoiceFailed.
struct ListAudioDevices {
    RequestId request;
    AudioKind kind = AudioKind::INPUT;
};

// By exact name, since indexes change across runs; applies to a running call too. Answered by
// AudioDevicesListed, or VoiceFailed (and nothing is remembered).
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

// Kept in memory only: the UI stores its choice and sends it again at startup. Without
// `automatic_sensitivity`, only sound at or above `sensitivity_db` is sent (dBFS, -100 to 0; -100
// sends everything). No reply.
struct SetVoiceProcessing {
    RequestId request;
    NoiseSuppression noise_suppression = NoiseSuppression::HIGH;
    bool automatic_sensitivity = true;
    float sensitivity_db = -50;
};

// Whether a shared screen may be encoded on the GPU, where one can; it applies during a share too. Kept
// in memory only, like SetVoiceProcessing. No reply.
struct SetHardwareEncoding {
    RequestId request;
    bool enabled = true;
};

enum class MicrophoneCheck {
    OFF,
    METER,
    // Also plays the microphone back as a call would send it, with echo cancellation off: meant for
    // headphones.
    LISTEN,
};

// Works outside a call; sends MicrophoneLevel every 50 ms until OFF. LISTEN is refused during a call
// ("in_call"). Failures are VoiceFailed with this request.
struct CheckMicrophone {
    RequestId request;
    MicrophoneCheck mode = MicrophoneCheck::OFF;
};

// A GIF of Klipy's.
struct Gif {
    std::string title;

    // An animated WebP, to share.
    std::string url;

    // The same one small, and its size in pixels.
    std::string preview;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

// Searches Klipy. Pages count from 1. Answered by GifsFound or GifSearchFailed.
struct SearchGifs {
    RequestId request;
    std::string text;
    int page = 1;
};

// Downloads a GIF from Klipy's servers into memory; other URLs fail. Works without an API key.
// Answered by GifReady or GifFetchFailed.
struct FetchGif {
    RequestId request;
    std::string url;
};

inline constexpr std::size_t MAX_LINKED_IMAGE_BYTES = std::size_t { 16 } * 1024 * 1024;

// Downloads an image that a message links to, from any public https server; servers on this computer
// or a private network are refused. The file may be something else than an image, and is gone the
// next time the core starts. Answered by LinkedImageReady or LinkedImageFailed.
struct FetchLinkedImage {
    RequestId request;
    std::string url;
};

using Command = std::variant<Ping, SignIn, JoinGuild, AnswerOriginChange, RefreshGuild, RefreshAccount, SetSetting, ViewGuild, OpenChannel,
    CloseChannel, LoadOlderMessages, LoadNewerMessages, LoadMessagesAround, SendMessage, RetryMessage, DiscardMessage, EditMessage, DeleteMessage, ReactToMessage, PinMessage, ListPins, SaveDraft,
    FetchAttachment,     SignOut, UpdateProfile, SetAvatar, RemoveAvatar, ChangeUsername, ChangeEmail, ChangePassword, RegenerateRecoveryCode, ListIdSessions,
    RevokeIdSession, SignOutEverywhere, DeleteAccount, FetchAvatar, FetchGuildIcon, FetchGuildEmoji, FetchProfile, ManageGuild, LeaveGuild, SearchMessages, JoinVoice, LeaveVoice,
    SetVoiceMuted, SetVoiceDeafened, ListAudioDevices, SelectAudioDevice, SetPresence, SendTyping, SetVideo, WatchShareableApps, WatchVideo, UnwatchVideo, SetScreenVolume, SetMemberVolume, SetVoiceProcessing, SetHardwareEncoding, CheckMicrophone, SearchGifs, FetchGif, FetchLinkedImage>;

// Events: what the core tells the UI.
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
    std::vector<MemberVolume> member_volumes;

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

struct GuildIconReady {
    RequestId request;
    std::string origin;
    std::string hash;
    std::filesystem::path path;
};

struct GuildIconFailed {
    RequestId request;
    std::string origin;
    std::string hash;
    Failure failure;
};

struct GuildEmojiReady {
    RequestId request;
    std::string origin;
    std::string hash;
    std::filesystem::path path;
};

struct GuildEmojiFailed {
    RequestId request;
    std::string origin;
    std::string hash;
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

// A guild session was renewed or revalidated.
struct GuildUpdated {
    Guild guild;
};

// A guild session can no longer be used (revoked, banned, expired, untrusted issuer) and was
// removed. Joining again needs JoinGuild.
struct GuildSessionLost {
    std::string origin;
    Failure reason;
};

// The state is immutable and safe to keep.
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

// Background polling results since the previous poll: events that concern the user in full, counts
// for the rest. Sent only when something happened; not applied to the loaded state.
struct GuildActivity {
    std::string origin;
    std::vector<GuildNotice> notices;

    // Every event the user may see, and new messages per channel the user may see.
    std::uint64_t events = 0;
    std::vector<ChannelActivity> channels;
};

// A live event the loaded state does not hold (message events), in the guild's order. Member events
// arrive as GuildStateChanged; structural ones reload the guild.
struct GuildLiveEvent {
    std::string origin;
    GuildNotice event;
};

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

// The file is owner-only and its contents never change.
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

// Every voice state in the channels the user can view. Active guilds only; empty when a guild stops
// being active.
struct VoiceStatesChanged {
    std::string origin;
    std::shared_ptr<const std::vector<VoiceState>> states;
};

// Members not listed are offline. Active guilds only; empty and not `active` when a guild stops
// being active.
struct PresencesChanged {
    std::string origin;
    std::shared_ptr<const std::vector<MemberPresence>> presences;
    bool active = true;
};

// In the order they started. Someone stops typing after 10 seconds without a frame, or with their
// next message.
struct TypingChanged {
    std::string origin;
    std::string channel_id;
    std::vector<std::string> member_ids;
};

// Member IDs.
struct VoiceSpeakers {
    std::vector<std::string> identities;
};

// While the microphone is checked: the loudest level since the last one in dBFS (-100 to 0), after
// noise suppression, and whether the input sensitivity let it through.
struct MicrophoneLevel {
    float level_db = -100;
    bool open = false;
};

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

    bool operator==(const ShareableApp&) const = default;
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

enum class GifProblem {
    // There is no API key, or Klipy does not accept it: no search will work.
    INVALID_KEY,
    RATE_LIMITED,
    // The network, or an outage at Klipy.
    UNREACHABLE,
    // An answer that makes no sense, or a request Klipy refused.
    FAILED,
};

struct GifFailure {
    GifProblem problem = GifProblem::FAILED;
    std::string message;
};

struct GifsFound {
    RequestId request;
    std::vector<Gif> gifs;
    bool more = false;
};

struct GifSearchFailed {
    RequestId request;
    GifFailure failure;
};

struct GifReady {
    RequestId request;
    std::string url;

    // The file's bytes.
    std::string image;
};

struct GifFetchFailed {
    RequestId request;
    std::string url;
    GifFailure failure;
};

struct LinkedImageReady {
    RequestId request;
    std::filesystem::path path;
};

struct LinkedImageFailed {
    RequestId request;
    std::string message;
};

using Event = std::variant<Pong, GuildStateChanged, GuildActivity, GuildLiveEvent, ChannelMessagesChanged, ChannelMessagesFailed,
    MessageQueued, MessageSent, MessageSendFailed, MessageActionDone, MessageActionFailed, AttachmentReady, AttachmentFailed, GuildLoadFailed, EventsDropped, Restored, StorageFailed, SignedIn, AccountUpdated, SignedOut, GuildUpdated,
    GuildSessionLost, SignInFailed, ConfirmOriginChange, GuildJoined, GuildJoinFailed, AccountActionDone, AccountActionFailed,
    IdSessionsListed, AvatarReady, AvatarFailed, GuildIconReady, GuildIconFailed, GuildEmojiReady, GuildEmojiFailed, ProfileFetched, ProfileFetchFailed, GuildConnectionChanged, GuildActionDone, GuildActionFailed, GuildLeft, GuildLeaveFailed, MessagesFound, MessagesFailed, PinsListed, PinsFailed, PinsChanged, VoiceConnectionChanged, VoiceStatesChanged,
    VoiceSpeakers, AudioDevicesListed, VoiceFailed, PresencesChanged, TypingChanged, LocalVideoChanged, VideoTracksChanged, ShareableAppsChanged, MicrophoneLevel, GifsFound, GifSearchFailed, GifReady, GifFetchFailed, LinkedImageReady, LinkedImageFailed>;

struct KlipyConfig {
    // Without one there is no GIF search.
    std::string key;
    std::string origin = "https://api.klipy.com";
};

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

    // For tests only.
    std::function<WallTime()> wall_clock;

    // Logs commands, events and traffic for Core::debug_entries while set_debug_recording(true) is in
    // effect. Secrets are redacted, but message contents are kept in memory.
    bool debug_capture = false;

    // Starts the voice engine up front so the first call doesn't wait for audio. Off in tests.
    bool preload_audio = false;

    KlipyConfig klipy = { };
};

// The core's whole interface (client spec §2). The core runs its own threads; the UI only submits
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

    // Call on the UI thread after a wake.
    [[nodiscard]] std::vector<Event> drain();

    // Thread-safe.
    [[nodiscard]] RequestId next_request_id() noexcept;

    // Where an avatar from `issuer` lives in the cache directory, if an earlier FetchAvatar (or
    // run) put it there. For the UI thread: it only looks at the disk.
    [[nodiscard]] std::optional<std::filesystem::path> cached_avatar(const std::string& issuer, const std::string& url) const;

    // Like cached_avatar, for a guild's picture.
    [[nodiscard]] std::optional<std::filesystem::path> cached_guild_icon(const std::string& origin, const std::string& hash) const;

    // Like cached_avatar, for a custom emoji's image.
    [[nodiscard]] std::optional<std::filesystem::path> cached_guild_emoji(const std::string& origin, const std::string& hash) const;

    // False when this build cannot encode on the GPU.
    [[nodiscard]] static bool hardware_encoding_supported() noexcept;

    // The same input for the core's lifetime; thread-safe.
    [[nodiscard]] std::shared_ptr<VideoInput> camera_input() const;

    // Like camera_input().
    [[nodiscard]] std::shared_ptr<VideoInput> screen_input() const;

    // The newest frames of a member's camera or screen while it is watched. Asking again for a track
    // whose feed is still held returns that same feed. Thread-safe.
    [[nodiscard]] std::shared_ptr<VideoFeed> video_feed(const std::string& member_id, VideoSource source) const;

    // Opens a video attachment with the guild session, or a video on any public https server, to read in
    // parts. Thread-safe.
    [[nodiscard]] std::shared_ptr<MediaStream> open_attachment(const std::string& origin, const std::string& attachment_id) const;
    [[nodiscard]] std::shared_ptr<MediaStream> open_linked_video(const std::string& url) const;

    // Only record while a console is open: the log holds copies of whole message lists. Stopping
    // forgets what was recorded.
    void set_debug_recording(bool recording);

    // Debug entries with an ID above `after`, oldest first; empty without Config::debug_capture.
    // Thread-safe.
    [[nodiscard]] std::vector<DebugEntry> debug_entries(std::uint64_t after = 0) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace binguschat::core
