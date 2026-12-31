// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "net/http.hpp"

#include <glaze/core/common.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace binguschat::core::net {

inline constexpr const char* PROTOCOL_HEADER = "Binguschat-Protocol";

} // namespace binguschat::core::net

// The ID and guild endpoints the client uses, as request builders and JSON shapes. Field names match
// the servers' snake_case JSON; timestamps stay strings here and are parsed by the caller.
namespace binguschat::core::net::id_api {

inline constexpr int PROTOCOL_VERSION = 1;

struct LoginBody {
    std::string login;
    std::string password;
};

struct LoginResponse {
    std::string session_id;
    std::string token;
    std::string expires_at;
};

struct MeResponse {
    std::string id;
    std::string issuer;
    std::string username;
    std::string display_name;
    std::string bio;
    std::optional<std::string> avatar;
    std::int64_t profile_version = 0;
    std::optional<std::string> email;
    bool email_verified = false;
    bool activation_pending = false;
    std::string session_id;
    std::string expires_at;
};

struct AdmissionBody {
    std::string guild;
    std::string challenge;
};

struct AdmissionResponse {
    std::string proof;
};

// Profile patches, avatar removal and username changes answer with the public profile.
struct ProfileResponse {
    std::string username;
    std::string display_name;
    std::string bio;
    std::optional<std::string> avatar;
    std::int64_t profile_version = 0;
};

// What an ID server publishes about any of its users.
struct PublicProfileResponse {
    std::string id;
    std::string issuer;
    std::string username;
    std::string display_name;
    std::string bio;
    std::optional<std::string> avatar;
    std::int64_t profile_version = 0;
};

struct AvatarResponse {
    std::string avatar;
    std::int64_t profile_version = 0;
};

// Unset members are left out of the JSON, so the server leaves them as they are.
struct ProfileBody {
    std::optional<std::string> display_name;
    std::optional<std::string> bio;
};

struct UsernameBody {
    std::string username;
    std::string password;
};

struct EmailBody {
    std::string email;
    std::string password;
};

struct PasswordChangeBody {
    std::string current_password;
    std::string new_password;
};

struct PasswordBody {
    std::string password;
};

struct RecoveryCodeResponse {
    std::string recovery_code;
};

struct EmailChangeResponse {
    bool verification_email_sent = false;
};

struct SessionData {
    std::string session_id;
    std::string created_at;
    std::string last_activity_at;
    std::string expires_at;
    bool current = false;
};

[[nodiscard]] HttpRequest login(const std::string& issuer, const LoginBody& body);
[[nodiscard]] HttpRequest logout(const std::string& issuer, const std::string& token);
[[nodiscard]] HttpRequest logout_all(const std::string& issuer, const std::string& token, const PasswordBody& body);
[[nodiscard]] HttpRequest me(const std::string& issuer, const std::string& token);
[[nodiscard]] HttpRequest update_profile(const std::string& issuer, const std::string& token, const ProfileBody& body);
[[nodiscard]] HttpRequest set_avatar(const std::string& issuer, const std::string& token, std::string image, const std::string& content_type);
[[nodiscard]] HttpRequest remove_avatar(const std::string& issuer, const std::string& token);
[[nodiscard]] HttpRequest change_username(const std::string& issuer, const std::string& token, const UsernameBody& body);
[[nodiscard]] HttpRequest change_email(const std::string& issuer, const std::string& token, const EmailBody& body);
[[nodiscard]] HttpRequest change_password(const std::string& issuer, const std::string& token, const PasswordChangeBody& body);
[[nodiscard]] HttpRequest regenerate_recovery_code(const std::string& issuer, const std::string& token, const PasswordBody& body);
[[nodiscard]] HttpRequest sessions(const std::string& issuer, const std::string& token);
[[nodiscard]] HttpRequest revoke_session(const std::string& issuer, const std::string& token, const std::string& session_id);
[[nodiscard]] HttpRequest delete_account(const std::string& issuer, const std::string& token, const PasswordBody& body);

// A user's public profile (no session).
[[nodiscard]] HttpRequest public_profile(const std::string& issuer, const std::string& subject);

// A public avatar image (no session), saved to `destination`.
[[nodiscard]] HttpRequest download_avatar(const std::string& url, const std::filesystem::path& destination);
[[nodiscard]] HttpRequest guild_admission(const std::string& issuer, const std::string& token, const AdmissionBody& body);

} // namespace binguschat::core::net::id_api

namespace binguschat::core::net::guild_api {

inline constexpr int PROTOCOL_VERSION = 1;

struct Discovery {
    std::string origin;
    std::string guild_id;
    int protocol_version = 0;
    std::string membership;
    int identity_freshness_days = 0;
    int identity_grace_days = 0;
};

struct Challenge {
    std::string challenge;
    std::string expires_at;
};

struct CreateSessionBody {
    std::string proof;
    std::optional<std::string> invite;
};

struct ProofBody {
    std::string proof;
};

struct Session {
    std::optional<std::string> token;
    std::string session_id;
    std::string member_id;
    std::string idle_expires_at;
    std::string identity_revalidate_at;
    std::string identity_hard_expires_at;
    bool revalidation_due = false;
};

// Small and quick: discovery runs on every initial connection.
[[nodiscard]] HttpRequest discovery(const std::string& origin);
[[nodiscard]] HttpRequest create_challenge(const std::string& origin);
[[nodiscard]] HttpRequest create_session(const std::string& origin, const CreateSessionBody& body);

struct PermissionSet {
    bool manage_guild = false;
    bool manage_roles = false;
    bool manage_invites = false;
    bool kick_members = false;
    bool ban_members = false;
    bool manage_channels = false;
    bool manage_emojis = false;
    bool view_channel = false;
    bool read_history = false;
    bool send_messages = false;
    bool manage_messages = false;
    bool connect = false;
    bool speak = false;
    bool video = false;
    bool stream = false;
    bool moderate_voice = false;
};

struct ChannelPermissions {
    bool view_channel = false;
    bool read_history = false;
    bool send_messages = false;
    bool manage_messages = false;
    bool connect = false;
    bool speak = false;
    bool video = false;
    bool stream = false;
};

struct ChannelOverride {
    std::string role_id;
    std::optional<bool> view_channel;
    std::optional<bool> read_history;
    std::optional<bool> send_messages;
    std::optional<bool> manage_messages;
    std::optional<bool> connect;
    std::optional<bool> speak;
    std::optional<bool> video;
    std::optional<bool> stream;
};

struct Channel {
    std::string id;
    std::string name;
    std::string type;
    std::optional<std::string> topic;
    int position = 0;
    int slowmode_seconds = 0;
    ChannelPermissions permissions;
    std::optional<std::vector<ChannelOverride>> overrides;
};

struct Role {
    std::string id;
    std::string name;
    int color = 0;
    int position = 0;
    bool is_everyone = false;
    PermissionSet permissions;
};

struct Emoji {
    std::string id;
    std::string name;
    std::string hash;
    bool animated = false;
    std::optional<std::string> creator_id;
};

struct Member {
    std::string id;
    std::string issuer;
    std::string subject;
    std::optional<std::string> username;
    std::optional<std::string> display_name;
    std::optional<std::string> bio;
    std::optional<std::string> avatar;
    std::int64_t profile_version = 0;
    std::optional<std::string> joined_at;
    bool is_owner = false;
    std::vector<std::string> role_ids;
};

struct GuildInfo {
    std::string guild_id;
    std::string origin;
    std::string name;
    std::string membership_mode;
    std::optional<std::string> owner_member_id;
    std::optional<std::string> icon_hash;
};

struct Self {
    Member member;
    PermissionSet permissions;
    int top_role_position = 0;
};

struct Snapshot {
    std::string cursor;
    GuildInfo guild;
    Self self;
    std::vector<Channel> channels;
    std::vector<Role> roles;
    std::vector<Emoji> emojis;
};

// The members endpoint's largest page.
inline constexpr int MEMBER_PAGE_SIZE = 200;

// The requests below need the guild session; the coordinator's guild-call path adds it.

// The guild as of one event cursor: guild info, self, visible channels and roles.
[[nodiscard]] HttpRequest snapshot(const std::string& origin);

// Active members ordered by ID, starting after `after` (a member ID) when given.
[[nodiscard]] HttpRequest members(const std::string& origin, const std::optional<std::string>& after);

// Extends the session's inactivity deadline.
[[nodiscard]] HttpRequest renew_session(const std::string& origin);

// Ends one of the member's guild sessions (signing out ends this client's own).
[[nodiscard]] HttpRequest end_session(const std::string& origin, const std::string& session_id);

// Resets identity freshness with a fresh proof; may return a replacement token.
[[nodiscard]] HttpRequest revalidate_session(const std::string& origin, const ProofBody& body);

struct AttachmentData {
    std::string id;
    std::string filename;
    std::int64_t size = 0;
    std::string url;
    std::optional<int> width;
    std::optional<int> height;
    std::string content_type;
    std::optional<std::string> hash;
    std::optional<std::string> thumbnail_hash;
};

struct MessageReplyData {
    std::string id;
    std::string cursor;
    std::string author_member_id;
    std::optional<std::string> excerpt;
    bool deleted = false;
};

struct ReactionData {
    std::string emoji;
    int count = 0;
    bool me = false;
};

struct EmbedImageData {
    std::string url;
    std::optional<int> width;
    std::optional<int> height;
};

struct EmbedVideoData {
    std::string url;
};

struct EmbedData {
    std::string url;
    std::string site_name;
    std::optional<std::string> title;
    std::optional<std::string> description;
    std::optional<EmbedImageData> image;
    std::optional<EmbedVideoData> video;
    std::optional<std::string> published_at;
};

// A message or its tombstone, as history, sends, edits and message events carry it.
struct MessageData {
    std::string id;
    std::string channel_id;
    std::string author_member_id;
    std::string client_message_id;
    std::optional<std::string> content;
    int revision = 0;
    std::string cursor;
    std::string created_at;
    std::optional<std::string> edited_at;
    bool deleted = false;
    std::vector<AttachmentData> attachments;
    std::vector<std::string> mentions;
    std::optional<MessageReplyData> reply_to;

    // Absent from guilds without reactions. `me` is always false in events.
    std::optional<std::vector<ReactionData>> reactions;

    // Absent from guilds without pins.
    std::optional<bool> pinned;

    // Absent from guilds without system entries: "default".
    std::optional<std::string> kind;

    // Absent from guilds without link previews.
    std::optional<std::vector<EmbedData>> embeds;
};

// A pinned message, as the pins list and message.pinned events carry it.
struct PinData {
    std::string cursor;
    std::string pinned_by_member_id;
    std::string pinned_at;
    MessageData message;
};

inline constexpr int PIN_PAGE_SIZE = 25;

// A message.reactions_updated event: the message's reactions after `member_id` changed one, with
// `me` describing that member.
struct MessageReactionsData {
    std::string message_id;
    std::string member_id;
    std::vector<ReactionData> reactions;
};

// A message.embeds_updated event: the previews of the message's links at `revision`.
struct MessageEmbedsData {
    std::string message_id;
    int revision = 0;
    std::vector<EmbedData> embeds;
};

// Matches the search endpoint's default page size.
inline constexpr int SEARCH_PAGE_SIZE = 25;

struct SearchQuery {
    std::string text;
    std::vector<std::string> author_ids;
    std::vector<std::string> channel_ids;
    std::vector<std::string> mentions;

    // "attachment" or "image".
    std::optional<std::string> has;

    // ISO timestamps.
    std::optional<std::string> from;
    std::optional<std::string> until;

    std::optional<std::string> before;
};

struct SendMessageBody {
    std::string client_message_id;

    // Optional when attachments are sent.
    std::optional<std::string> content;
    std::vector<std::string> attachment_ids;
    std::optional<std::string> reply_to_id;
};

struct EditMessageBody {
    std::string content;
    int expected_revision = 0;
};

// The history endpoint's largest page.
inline constexpr int MESSAGE_PAGE_SIZE = 100;

// Without cursors: the latest messages, newest first. `before`: older ones, newest first. `after`:
// newer ones, oldest first. IDs and cursors are checked by the caller, so they need no escaping.
[[nodiscard]] HttpRequest messages(const std::string& origin, const std::string& channel_id, const std::optional<std::string>& before,
    const std::optional<std::string>& after, int limit);
// Newest first. IDs and cursors are checked by the caller; the text and timestamps are escaped.
[[nodiscard]] HttpRequest search_messages(const std::string& origin, const SearchQuery& query);
[[nodiscard]] HttpRequest send_message(const std::string& origin, const std::string& channel_id, const SendMessageBody& body);
[[nodiscard]] HttpRequest edit_message(const std::string& origin, const std::string& channel_id, const std::string& message_id,
    const EditMessageBody& body);
// Uploads a file as a pending attachment of the caller, named `filename`.
[[nodiscard]] HttpRequest upload_attachment(const std::string& origin, const std::filesystem::path& file, const std::string& filename);
[[nodiscard]] HttpRequest upload_thumbnail(const std::string& origin, const std::string& attachment_id, const std::filesystem::path& file);
[[nodiscard]] HttpRequest download_thumbnail(const std::string& origin, const std::string& attachment_id, const std::filesystem::path& destination);

// Downloads an attachment into `destination`. Built from the origin and ID, never from a URL the
// guild sent, so the session token only ever goes to the guild itself.
[[nodiscard]] HttpRequest download_attachment(const std::string& origin, const std::string& attachment_id, const std::filesystem::path& destination);

// The same file, to read in parts.
[[nodiscard]] HttpRequest read_attachment(const std::string& origin, const std::string& attachment_id);

[[nodiscard]] HttpRequest delete_message(const std::string& origin, const std::string& channel_id, const std::string& message_id);

// Adds or removes the caller's reaction; the emoji is escaped.
[[nodiscard]] HttpRequest react(const std::string& origin, const std::string& channel_id, const std::string& message_id, const std::string& emoji,
    bool add);

// A channel's pins, newest first; the cursor is checked by the caller.
[[nodiscard]] HttpRequest pins(const std::string& origin, const std::string& channel_id, const std::optional<std::string>& before);
[[nodiscard]] HttpRequest pin(const std::string& origin, const std::string& channel_id, const std::string& message_id, bool pin);

// Guild management (guild spec §6).
struct GuildPatch {
    std::optional<std::string> name;
    std::optional<std::string> membership_mode;
};

struct EmojiPatch {
    std::string name;
};

struct ChannelBody {
    std::string name;
    std::optional<std::string> topic;
    int slowmode_seconds = 0;
    std::string type;
};

struct ChannelPatch {
    std::optional<std::string> name;
    std::optional<std::string> topic;
    std::optional<int> position;
    std::optional<int> slowmode_seconds;
};

// Null values inherit the role's guild-wide setting; all null removes the override.
struct OverrideBody {
    std::optional<bool> view_channel;
    std::optional<bool> read_history;
    std::optional<bool> send_messages;
    std::optional<bool> manage_messages;
    std::optional<bool> connect;
    std::optional<bool> speak;
    std::optional<bool> video;
    std::optional<bool> stream;
};

struct RoleBody {
    std::string name;
    int color = 0;
    PermissionSet permissions;
};

struct RolePatch {
    std::optional<std::string> name;
    std::optional<int> color;
    std::optional<int> position;
    std::optional<PermissionSet> permissions;
};

struct MemberRolesBody {
    std::vector<std::string> role_ids;
};

struct BanBody {
    std::optional<std::string> reason;
};

struct InviteBody {
    int max_uses = 1;
    std::int64_t expires_in_seconds = 0;
};

// A created channel or role; only its ID matters here.
struct Created {
    std::string id;
};

struct BanData {
    std::string member_id;
    std::optional<std::string> username;
    std::optional<std::string> display_name;
    std::optional<std::string> reason;
    std::optional<std::string> created_by_member_id;
    std::string created_at;
};

struct InviteData {
    std::string id;
    std::optional<std::string> created_by_member_id;
    int remaining_uses = 0;
    std::string created_at;
    std::string expires_at;
};

struct CreatedInviteData {
    std::string invite;
    std::string id;
    int remaining_uses = 0;
    std::string expires_at;
};

struct AuditEntryData {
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
    std::string created_at;
};

inline constexpr int AUDIT_PAGE_SIZE = 100;

[[nodiscard]] HttpRequest update_guild(const std::string& origin, const GuildPatch& body);
[[nodiscard]] HttpRequest set_icon(const std::string& origin, std::string image, const std::string& content_type);
[[nodiscard]] HttpRequest remove_icon(const std::string& origin);
[[nodiscard]] HttpRequest download_icon(const std::string& origin, const std::string& hash, const std::filesystem::path& destination);
[[nodiscard]] HttpRequest create_emoji(const std::string& origin, const std::string& name, std::string image, const std::string& content_type);
[[nodiscard]] HttpRequest rename_emoji(const std::string& origin, const std::string& emoji_id, const std::string& name);
[[nodiscard]] HttpRequest delete_emoji(const std::string& origin, const std::string& emoji_id);
[[nodiscard]] HttpRequest download_emoji(const std::string& origin, const std::string& hash, const std::filesystem::path& destination);
[[nodiscard]] HttpRequest create_channel(const std::string& origin, const ChannelBody& body);
[[nodiscard]] HttpRequest update_channel(const std::string& origin, const std::string& channel_id, const ChannelPatch& body);
[[nodiscard]] HttpRequest delete_channel(const std::string& origin, const std::string& channel_id);
[[nodiscard]] HttpRequest set_channel_override(const std::string& origin, const std::string& channel_id, const std::string& role_id,
    const OverrideBody& body);
[[nodiscard]] HttpRequest create_role(const std::string& origin, const RoleBody& body);
[[nodiscard]] HttpRequest update_role(const std::string& origin, const std::string& role_id, const RolePatch& body);
[[nodiscard]] HttpRequest delete_role(const std::string& origin, const std::string& role_id);
[[nodiscard]] HttpRequest set_member_roles(const std::string& origin, const std::string& member_id, const MemberRolesBody& body);
[[nodiscard]] HttpRequest kick_member(const std::string& origin, const std::string& member_id);
[[nodiscard]] HttpRequest leave(const std::string& origin);
[[nodiscard]] HttpRequest bans(const std::string& origin);
[[nodiscard]] HttpRequest ban_member(const std::string& origin, const std::string& member_id, const BanBody& body);
[[nodiscard]] HttpRequest unban_member(const std::string& origin, const std::string& member_id);
[[nodiscard]] HttpRequest invites(const std::string& origin);
[[nodiscard]] HttpRequest create_invite(const std::string& origin, const InviteBody& body);
[[nodiscard]] HttpRequest revoke_invite(const std::string& origin, const std::string& invite_id);
[[nodiscard]] HttpRequest audit(const std::string& origin, const std::optional<std::string>& before);

struct VoiceJoin {
    std::string url;
    std::string token;
    std::string expires_at;
};

// A member's voice state, from GET /voice and as the socket's `voice` frame carries it (whose `v`
// and `op` are skipped). `channel_id` is null once the member has left voice.
struct VoiceStateData {
    std::string member_id;
    std::optional<std::string> channel_id;
    bool self_mute = false;
    bool self_deaf = false;
    bool server_mute = false;
    bool camera = false;
    bool screen = false;
};

struct VoiceSelfBody {
    bool self_mute = false;
    bool self_deaf = false;
};

struct VoiceMuteBody {
    bool server_mute = false;
};

// A member's presence, from GET /presence and as the socket's `presence` frame carries it.
struct PresenceData {
    std::string member_id;
    std::string status;
};

struct PresenceBody {
    std::string status;
};

struct PresenceLease {
    int lease_seconds = 0;
};

struct TypingData {
    std::string channel_id;
    std::string member_id;
};

[[nodiscard]] HttpRequest typing(const std::string& origin, const std::string& channel_id);

// Presence (guild spec §9). The requests need the guild session.
[[nodiscard]] HttpRequest presences(const std::string& origin);
[[nodiscard]] HttpRequest report_presence(const std::string& origin, const PresenceBody& body);

// Voice (voice spec §3 to §5). The requests need the guild session.
[[nodiscard]] HttpRequest join_voice(const std::string& origin, const std::string& channel_id);
[[nodiscard]] HttpRequest voice_states(const std::string& origin);
[[nodiscard]] HttpRequest set_voice_self(const std::string& origin, const VoiceSelfBody& body);
[[nodiscard]] HttpRequest set_voice_server_mute(const std::string& origin, const std::string& channel_id, const std::string& member_id,
    const VoiceMuteBody& body);
[[nodiscard]] HttpRequest disconnect_voice_member(const std::string& origin, const std::string& channel_id, const std::string& member_id);

// One durable event, as the socket and background polls send it. `data` is the resource as it is
// now, kept as raw JSON ("null" when it no longer exists).
struct EventFrame {
    int v = 0;
    std::string op;
    std::string cursor;
    std::string type;
    std::optional<std::string> channel_id;
    std::optional<std::string> resource_id;
    std::optional<int> revision;
    glz::raw_json data;
};

// Just enough of a socket frame to tell what it is.
struct FrameHead {
    int v = 0;
    std::string op;
};

// The socket's first frame: events after `cursor` follow.
struct ReadyFrame {
    int v = 0;
    std::string op;
    std::string cursor;
    bool resumed = false;
};

// The part of a message's data that decides whether it concerns the user.
struct MessageMentions {
    std::vector<std::string> mentions;
};

struct PollChannelActivity {
    std::string channel_id;
    std::uint64_t messages = 0;
};

struct PollActivity {
    std::uint64_t events = 0;
    std::vector<PollChannelActivity> channels;
};

// A background poll's answer (guild spec §10).
struct PollResponse {
    int v = 0;
    std::string cursor;
    bool more = false;
    std::int64_t retention_seconds = 0;
    std::vector<EventFrame> relevant;
    PollActivity activity;
};

// The events after `after` (the current head when absent) that concern the caller, and counts for
// the rest. With a wait, the guild holds the request until something happens or the wait ends.
[[nodiscard]] HttpRequest poll(const std::string& origin, const std::optional<std::string>& after, std::chrono::seconds wait);

} // namespace binguschat::core::net::guild_api
