// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "debug_model.hpp"

#include <binguschat/core/core.hpp>

#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QByteArray>
#include <QDateTime>
#include <QSize>
#include <QString>
#include <QStringList>

#include <deque>
#include <memory>
#include <optional>
#include <vector>

namespace binguschat::ui {

// A guild's state as the core published it: immutable, shared, safe to keep on the UI thread.
using GuildStatePtr = std::shared_ptr<const core::GuildState>;

using ChannelMessagesPtr = std::shared_ptr<const core::ChannelMessages>;

// New messages since the last report, per channel ID.
using ChannelCounts = QList<QPair<QString, quint64>>;

struct AccountInfo {
    QString id;
    QString issuer;
    QString username;
    QString display_name;
    QString bio;
    QString email;
    bool email_verified = false;
    bool activation_pending = false;
    qint64 profile_version = 0;

    // The avatar downloaded on this device; empty without one, or until it is downloaded.
    QString avatar_file;

    // The name to show: the display name, else the username.
    [[nodiscard]] QString name() const;
};

struct PublicProfileInfo {
    QString username;
    QString display_name;
    QString bio;

    // Empty without a picture.
    QString avatar;

    // The name to show: the display name, else the username.
    [[nodiscard]] QString name() const;
};

// For notifications: from a guild's live events, or a mention background polling found.
struct IncomingMessage {
    QString id;
    QString channel_id;
    QString author_member_id;

    // As written: mentions are <@member-id>.
    QString content;
    QStringList mentions;
    QStringList attachments;

    // A system entry's kind (core::MESSAGE_KIND_PIN, ...); empty for a member's message. A pin entry's
    // `content` is the start of the pinned message.
    QString system_kind = { };
};

// A GIF to send: the picture to share, and a small one of `size` to show in a list.
struct GifInfo {
    QString title;
    QString url;
    QString preview;
    QSize size;

    // For a GIF saved from a file someone attached, which has no URL to share: the copy to send. Its
    // `url` and `preview` only identify it (see SavedGifs::key_of).
    QString file = { };
};

// One of the account's ID sessions (a signed-in device).
struct IdSessionRow {
    QString id;
    QDateTime created_at;
    QDateTime last_activity_at;
    QDateTime expires_at;
    bool current = false;
};

struct FoundMessage {
    QString id;
    QString channel_id;
    QString author_id;

    // As written: mentions are <@member-id>.
    QString content;
    QDateTime at;
    QString cursor;
    QStringList attachments;
};

// A message in its channel's pins. `cursor` is the pin's, which orders the pins newest first.
struct PinnedMessage {
    FoundMessage message;
    QString cursor;
    QString pinned_by;
    QDateTime pinned_at;
};

struct VoiceMemberState {
    QString member_id;
    QString channel_id;
    bool self_mute = false;
    bool self_deaf = false;
    bool server_mute = false;
    bool camera = false;
    bool screen = false;
};

// `width` and `height` are 0 when unknown.
struct VideoTrackInfo {
    QString member_id;
    core::VideoSource source = core::VideoSource::CAMERA;
    quint32 width = 0;
    quint32 height = 0;
    bool muted = false;
};

// An application playing sound, whose sound can go with the screen.
struct ShareableAppInfo {
    QString key;
    QString name;
    QString icon;
};

// The only place the UI touches the core (client spec §2). Core events are drained on the UI thread
// and turned into Qt signals.
class VideoThumbnails;

class Bridge : public QObject {
    Q_OBJECT

public:
    explicit Bridge(core::Config config = { }, QObject* parent = nullptr);
    ~Bridge() override;

    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
    Bridge(Bridge&&) = delete;
    Bridge& operator=(Bridge&&) = delete;

    // Each returns the request ID, or 0 if the core refused the command (overloaded or shutting down).
    quint64 ping(const QString& text);

    // `issuer` is the ID server as the user typed it; the core normalizes it.
    quint64 sign_in(const QString& issuer, const QString& login, const QString& password);

    // A guild address as the user typed it, and an invite code if the guild needs one.
    quint64 join_guild(const QString& origin, const QString& invite);
    void answer_origin_change(quint64 request, bool accept);

    // The user is looking at this guild; repeat every few minutes while it stays on screen.
    void view_guild(const QString& origin);
    void refresh_guild(const QString& origin);

    // Picks up profile changes made elsewhere, such as the ID server's web pages.
    void refresh_account();

    void save_setting(const QString& key, const QString& value);

    // Opens a view of a channel: its latest messages, kept current while the guild is active. Each
    // view, numbered by the caller, has its own window of history. Opening an open view reloads it.
    quint64 open_channel(quint64 view, const QString& origin, const QString& channel_id);
    void close_channel(quint64 view, const QString& origin, const QString& channel_id);
    quint64 load_older_messages(quint64 view, const QString& origin, const QString& channel_id);
    quint64 load_newer_messages(quint64 view, const QString& origin, const QString& channel_id);
    quint64 load_messages_around(quint64 view, const QString& origin, const QString& channel_id, const QString& cursor);

    void retry_message(const QString& client_message_id);
    void discard_message(const QString& client_message_id);

    // Queues a message with up to 10 files (local paths, read when uploaded). Answered by the
    // channel's messages, or message_action_failed if the core refused it outright.
    // `reply_to` is the message answered, or empty.
    quint64 send_message(const QString& origin, const QString& channel_id, const QString& content, const QStringList& files,
        const QString& reply_to = { });

    // `expected_revision` is the revision the user edited; a newer one fails as a conflict.
    quint64 edit_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& content, int expected_revision);
    quint64 delete_message(const QString& origin, const QString& channel_id, const QString& message_id);

    // Adds or removes the user's reaction; the open channel shows it at once.
    quint64 react(const QString& origin, const QString& channel_id, const QString& message_id, const QString& emoji, bool add);

    // Pins or unpins a message; needs manage_messages in its channel.
    quint64 pin_message(const QString& origin, const QString& channel_id, const QString& message_id, bool pin);

    // A page of a channel's pins, newest first, `before` being the cursor of the last pin of the
    // previous page. Answered by pins_listed or pins_failed.
    quint64 list_pins(const QString& origin, const QString& channel_id, const QString& before);

    // What the user typed but did not send; empty content removes it.
    void save_draft(const QString& origin, const QString& channel_id, const QString& content);

    // Downloads an attachment with the guild session; answered by attachment_ready or attachment_failed.
    quint64 fetch_attachment(const QString& origin, const QString& attachment_id, const QString& hash, bool thumbnail = false);

    // Downloads an image that a message links to; answered by linked_image_ready or linked_image_failed.
    quint64 fetch_linked_image(const QString& url);

    // A member's avatar already on this device (empty if not), and asking for one: answered by
    // avatar_ready or avatar_failed. Only pictures on the member's own ID server are fetched.
    [[nodiscard]] QString cached_avatar(const QString& issuer, const QString& url) const;
    quint64 fetch_avatar(const QString& issuer, const QString& url);

    // A guild's picture (the state's icon hash) already on this device (empty if not), and asking for
    // one with the guild session: answered by guild_icon_ready.
    [[nodiscard]] QString cached_guild_icon(const QString& origin, const QString& hash) const;
    quint64 fetch_guild_icon(const QString& origin, const QString& hash);

    // A custom emoji's image, the same way: answered by guild_emoji_ready.
    [[nodiscard]] QString cached_guild_emoji(const QString& origin, const QString& hash) const;
    quint64 fetch_guild_emoji(const QString& origin, const QString& hash);

    // A user's current profile from their own ID server (`subject` is the member's account ID):
    // answered by profile_fetched or profile_failed.
    quint64 fetch_profile(const QString& issuer, const QString& subject);

    // Account settings, answered by account_action_done or account_action_failed. Changes to the
    // account also come as account_changed.
    //
    // Signing out answers with signed_out (requested) at once, even offline: the sessions are
    // ended in the background and this account's data on the device is forgotten.
    void sign_out();
    quint64 update_profile(const std::optional<QString>& display_name, const std::optional<QString>& bio);

    // A square PNG, JPEG or WebP image; `content_type` names which.
    quint64 set_avatar(const QByteArray& image, const QString& content_type);
    quint64 remove_avatar();
    quint64 change_username(const QString& username, const QString& password);
    quint64 change_email(const QString& email, const QString& password);

    // The ID server ends every session: account_action_done (with the recovery code), then signed_out.
    quint64 change_password(const QString& current_password, const QString& new_password);
    quint64 regenerate_recovery_code(const QString& password);

    // Answered by sessions_listed or account_action_failed.
    quint64 list_sessions();
    quint64 revoke_session(const QString& session_id);
    quint64 sign_out_everywhere(const QString& password);
    quint64 delete_account(const QString& password);

    // Guild management, answered by guild_action_done or guild_action_failed. Changes to the guild
    // also come as guild_state_changed once it has loaded them.
    quint64 manage_guild(const QString& origin, core::GuildAction action);

    // Answered by guild_left or guild_leave_failed.
    quint64 leave_guild(const QString& origin);

    // Searches a guild's messages, newest first, `before` being the cursor of the last result of the
    // previous page. Answered by messages_found or messages_search_failed.
    quint64 search_messages(const QString& origin, const QString& text, const QStringList& author_ids, const QStringList& channel_ids,
        const QStringList& mentions, std::optional<core::SearchHas> has, const QString& before);

    // Whether this build has a key for GIF search.
    [[nodiscard]] bool gif_search_supported() const noexcept { return gif_search_supported_; }

    // Answered by gifs_found or gif_search_failed.
    quint64 search_gifs(const QString& text, int page);

    // Answered by gif_ready or gif_fetch_failed.
    quint64 fetch_gif(const QString& url);

    // Voice, one call at a time. Joining leaves the current call; progress comes as
    // voice_connection_changed and failures as voice_failed.
    void join_voice(const QString& origin, const QString& channel_id);
    void leave_voice();
    void set_voice_muted(bool muted);
    void set_voice_deafened(bool deafened);

    // The camera or the screen in the current call, off without `video`; answered by
    // local_video_changed or voice_failed. While it is on, captured frames go to camera_input() or
    // screen_input().
    quint64 set_video(
        core::VideoSource source, std::optional<core::VideoOptions> video = std::nullopt, std::optional<core::ScreenAudio> audio = std::nullopt);
    [[nodiscard]] std::shared_ptr<core::VideoInput> camera_input() const;
    [[nodiscard]] std::shared_ptr<core::VideoInput> screen_input() const;

    // While watching, shareable_apps_changed lists the applications playing sound.
    void watch_shareable_apps(bool watching);

    // See core::SetVoiceProcessing, core::SetHardwareEncoding and core::CheckMicrophone; levels come with microphone_level.
    void set_voice_processing(core::NoiseSuppression suppression, bool automatic_sensitivity, float sensitivity_db);
    void set_hardware_encoding(bool enabled);
    quint64 check_microphone(core::MicrophoneCheck mode);

    // A view (a tile) receives a member's video, at the quality its size needs; watching again changes
    // the quality. Frames go to video_feed().
    void watch_video(quint64 view, const QString& member_id, core::VideoSource source, core::VideoQuality quality);
    void unwatch_video(quint64 view, const QString& member_id, core::VideoSource source);
    void set_screen_volume(const QString& member_id, float volume);
    void set_member_volume(const QString& issuer, const QString& subject, int percent);

    // What names a user, whichever guild they are in.
    [[nodiscard]] static QString member_volume_key(const QString& issuer, const QString& subject);
    [[nodiscard]] std::shared_ptr<core::MediaStream> open_attachment(const QString& origin, const QString& attachment_id) const;
    [[nodiscard]] std::shared_ptr<core::MediaStream> open_linked_video(const QString& url) const;
    [[nodiscard]] std::shared_ptr<core::VideoFeed> video_feed(const QString& member_id, core::VideoSource source) const;

    // The status every guild shows for the user; nothing is reported before the first call.
    void set_presence(core::PresenceStatus status);

    // The user is typing in the channel; call it on every edit, the core spaces the reports out.
    void send_typing(const QString& origin, const QString& channel_id);

    // Answered by audio_devices_listed, or voice_failed. Choosing is remembered across runs.
    quint64 list_audio_devices(core::AudioKind kind);
    quint64 select_audio_device(core::AudioKind kind, const QString& name);

    // Where pictures pasted into the composer are kept until their messages are sent; signing out
    // removes them. Empty without a cache directory.
    [[nodiscard]] QString pasted_directory() const;

    // Of videos on this device; send_message() sends them along.
    [[nodiscard]] VideoThumbnails& thumbnails() const;

    // Where copies of saved GIFs go; empty when nothing is kept on this device.
    [[nodiscard]] QString saved_gifs_directory() const;

    // Whether the core's debug log records: only while the debug window is open. Stopping forgets it.
    void set_debug_recording(bool recording);

    // What the core recorded after the record with ID `after` (core::Config::debug_capture).
    [[nodiscard]] std::vector<DebugRecord> debug_records(quint64 after) const;

signals:
    void pong(quint64 request, const QString& text, quint64 handled);

    // Always the first signal: whether an account was signed in when the client last ran.
    void restored(bool signed_in, const QString& username, const QString& display_name);

    // Right after restored: the saved settings.
    void settings_restored(const QHash<QString, QString>& settings);

    // The volumes kept for users, in percent, by member_volume_key.
    void member_volumes_restored(const QHash<QString, int>& volumes);

    // Right after restored, once per saved draft.
    void draft_restored(const QString& origin, const QString& channel_id, const QString& content);

    // A guild session exists: restored at startup (in stored order), or just joined.
    void guild_added(const QString& origin);

    // A guild's state, loaded or changed. At startup, the saved copy (state->cached) comes first.
    void guild_state_changed(const QString& origin, const binguschat::ui::GuildStatePtr& state);
    void guild_load_failed(const QString& origin, const QString& message, bool outdated);
    void guild_connection_changed(const QString& origin, binguschat::core::GuildConnection connection);

    // The session was removed (revoked, banned, expired); joining again is needed.
    void guild_session_lost(const QString& origin, const QString& message);

    // Background polling saw new messages; `mentions` concern the user.
    void guild_activity(const QString& origin, const binguschat::ui::ChannelCounts& channels, int mentions);

    // The live socket saw a new message, by `author_member_id`, naming these member IDs; `system` for
    // a system entry.
    void live_message_created(const QString& origin, const QString& channel_id, const QString& author_member_id, const QStringList& mentions,
        bool system);

    // A new message in a guild: every one in an active guild, mentions in the others.
    void message_received(const QString& origin, const binguschat::ui::IncomingMessage& message);

    // Background polling counted new messages (no content) in a guild that is not active.
    void messages_counted(const QString& origin, const binguschat::ui::ChannelCounts& channels);

    void channel_messages_changed(const binguschat::ui::ChannelMessagesPtr& messages);

    // Opening or paging failed; messages already shown (from the cache, say) stay.
    void channel_messages_failed(quint64 request, quint64 view, const QString& origin, const QString& channel_id, const QString& message);

    void message_action_done(quint64 request);
    void message_action_failed(quint64 request, const QString& message);

    // `path` is the downloaded file, readable only by this user.
    void attachment_ready(quint64 request, const QString& path);
    void attachment_failed(quint64 request, const QString& message);

    void linked_image_ready(quint64 request, const QString& path);
    void linked_image_failed(quint64 request);

    void guild_joined(quint64 request, const QString& origin);
    void guild_join_failed(quint64 request, const QString& message);

    // The guild at `from` says its address is `to`; answer with answer_origin_change.
    void origin_change_requested(quint64 request, const QString& from, const QString& to);

    // The database could not be written; changes may not survive a restart.
    void storage_failed();

    void signed_in(quint64 request, const QString& username, const QString& display_name);

    // The whole account, whenever it is known or changes: restored, signed in, refreshed, edited,
    // or its avatar finished downloading.
    void account_changed(const binguschat::ui::AccountInfo& account);

    void avatar_ready(const QString& url, const QString& path);
    void guild_icon_ready(const QString& origin, const QString& hash, const QString& path);
    void guild_emoji_ready(const QString& origin, const QString& hash, const QString& path);

    void profile_fetched(quint64 request, const binguschat::ui::PublicProfileInfo& profile);

    // `not_found`: the ID server has no such account (any more).
    void profile_failed(quint64 request, bool not_found);

    // `recovery_code` is set for password changes and new recovery codes; `email_sent` for email changes.
    void account_action_done(quint64 request, const QString& recovery_code, bool email_sent);
    void account_action_failed(quint64 request, const QString& message);
    void sessions_listed(quint64 request, const QList<binguschat::ui::IdSessionRow>& sessions);

    void guild_action_done(quint64 request, const QString& origin, const binguschat::core::GuildActionResult& result);
    void guild_action_failed(quint64 request, const QString& origin, const QString& message);

    // The guild is forgotten on this device. `message` is ready to show to the user.
    void guild_left(quint64 request, const QString& origin);
    void guild_leave_failed(quint64 request, const QString& origin, const QString& message);

    // `more`: the page was full, so older results may follow.
    void messages_found(quint64 request, const QString& origin, const QList<binguschat::ui::FoundMessage>& messages, bool more);
    void messages_search_failed(quint64 request, const QString& origin, const QString& message);

    void gifs_found(quint64 request, const QList<binguschat::ui::GifInfo>& gifs, bool more);
    void gif_search_failed(quint64 request, binguschat::core::GifProblem problem);
    void gif_ready(const QString& url, const QByteArray& image);
    void gif_fetch_failed(const QString& url, binguschat::core::GifProblem problem);

    // `more`: the page was full, so older pins may follow.
    void pins_listed(quint64 request, const QString& origin, const QString& channel_id, const QList<binguschat::ui::PinnedMessage>& pins, bool more);
    void pins_failed(quint64 request, const QString& origin, const QString& channel_id, const QString& message);

    // Live changes to a channel's pins, from an active guild.
    void message_pinned(const QString& origin, const QString& channel_id, const binguschat::ui::PinnedMessage& pin);
    void message_unpinned(const QString& origin, const QString& channel_id, const QString& message_id);
    void pinned_message_edited(const QString& origin, const QString& channel_id, const binguschat::ui::FoundMessage& message);

    // `message` is ready to show to the user.
    void sign_in_failed(quint64 request, const QString& message);

    // The ID session ended. `requested`: the user signed out, and this account's guilds and data on
    // the device are gone. Otherwise it expired or was revoked (or the password changed), and
    // guild sessions stay until their own deadlines.
    void signed_out(const QString& message, bool requested);

    // The call's state; `reason` is empty unless disconnected.
    void voice_connection_changed(const QString& origin, const QString& channel_id, binguschat::core::VoiceConnection state, const QString& reason);

    // Everyone in the voice channels of an active guild.
    void voice_states_changed(const QString& origin, const QList<binguschat::ui::VoiceMemberState>& states);

    // Who else is typing in a channel of an active guild, in the order they started.
    void typing_changed(const QString& origin, const QString& channel_id, const QStringList& member_ids);

    // Who is online, idle or on do not disturb in an active guild; empty once it is not active.
    void presences_changed(const QString& origin, const QHash<QString, binguschat::core::PresenceStatus>& presences, bool active);

    void voice_speakers_changed(const QStringList& member_ids);

    // While the microphone is checked: in dBFS after noise suppression, and whether it is sent.
    void microphone_level(float level_db, bool open);

    void local_video_changed(binguschat::core::VideoSource source, binguschat::core::LocalVideoState state);

    // Every video track of the others in the call; empty once it ends.
    void video_tracks_changed(const QString& origin, const QString& channel_id, const QList<binguschat::ui::VideoTrackInfo>& tracks);
    void shareable_apps_changed(const QList<binguschat::ui::ShareableAppInfo>& apps);

    void audio_devices_listed(quint64 request, binguschat::core::AudioKind kind, const QStringList& devices, const QString& current);

    // `code` is the server's or the engine's; `message` is the one the server or engine gave.
    void voice_failed(quint64 request, const QString& code, const QString& message);

    // Events were lost while the UI was not draining; views must reload their state.
    void events_dropped(quint64 count);

private:
    void drain();
    void deliver(core::Event& event);
    void deliver_timed(core::Event& event);

    quint64 submit(core::Command command);

    std::unique_ptr<core::Core> core_;
    QString pasted_directory_;
    VideoThumbnails* thumbnails_ = nullptr;
    QString saved_gifs_directory_;
    bool gif_search_supported_ = false;

    // Events drained but not delivered yet. A slot that runs a nested event loop drains again inside it;
    // what that drains waits here, so events are never delivered out of order.
    std::deque<core::Event> undelivered_;
    bool delivering_ = false;
};

} // namespace binguschat::ui
