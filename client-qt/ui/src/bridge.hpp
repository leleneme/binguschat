// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "debug_model.hpp"

#include <binguschat/core/core.hpp>

#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace binguschat::ui {

// A guild's state as the core published it: immutable, shared, safe to keep on the UI thread.
using GuildStatePtr = std::shared_ptr<const core::GuildState>;

// An open channel's messages as the core published them: immutable, shared.
using ChannelMessagesPtr = std::shared_ptr<const core::ChannelMessages>;

// New messages since the last report, per channel ID.
using ChannelCounts = QList<QPair<QString, quint64>>;

// The only place the UI touches the core (client spec §5). It submits commands, and when the core
// wakes it, drains events on the UI thread and turns them into Qt signals. Core commands and events
// stay on this side of the bridge; widgets see Qt types, plus the core's immutable guild states.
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

    void save_setting(const QString& key, const QString& value);

    // Opens a channel: its latest messages, kept current while the guild is active. Opening it
    // again reloads it.
    quint64 open_channel(const QString& origin, const QString& channel_id);
    void close_channel(const QString& origin, const QString& channel_id);
    quint64 load_older_messages(const QString& origin, const QString& channel_id);

    // Unsent messages, by their client message ID.
    void retry_message(const QString& client_message_id);
    void discard_message(const QString& client_message_id);

    // Queues a message with up to 10 files (local paths, read when uploaded). Answered by the
    // channel's messages, or message_action_failed if the core refused it outright.
    quint64 send_message(const QString& origin, const QString& channel_id, const QString& content, const QStringList& files);

    // `expected_revision` is the revision the user edited; a newer one fails as a conflict.
    quint64 edit_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& content, int expected_revision);
    quint64 delete_message(const QString& origin, const QString& channel_id, const QString& message_id);

    // What the user typed but did not send; empty content removes it.
    void save_draft(const QString& origin, const QString& channel_id, const QString& content);

    // Downloads an attachment with the guild session; answered by attachment_ready or attachment_failed.
    quint64 fetch_attachment(const QString& origin, const QString& attachment_id);

    // What the core recorded after the record with ID `after` (core::Config::debug_capture).
    [[nodiscard]] std::vector<DebugRecord> debug_records(quint64 after) const;

signals:
    void pong(quint64 request, const QString& text, quint64 handled);

    // Always the first signal: whether an account was signed in when the client last ran.
    void restored(bool signed_in, const QString& username, const QString& display_name);

    // Right after restored: the saved settings.
    void settings_restored(const QHash<QString, QString>& settings);

    // Right after restored, once per saved draft.
    void draft_restored(const QString& origin, const QString& channel_id, const QString& content);

    // A guild session exists: restored at startup (in stored order), or just joined.
    void guild_added(const QString& origin);

    // A guild's state, loaded or changed. At startup, the saved copy (state->cached) comes first.
    void guild_state_changed(const QString& origin, const binguschat::ui::GuildStatePtr& state);
    void guild_load_failed(const QString& origin, const QString& message);

    // The session was removed (revoked, banned, expired); joining again is needed.
    void guild_session_lost(const QString& origin, const QString& message);

    // Background polling or the live socket saw new messages; `mentions` concern the user.
    void guild_activity(const QString& origin, const binguschat::ui::ChannelCounts& channels, int mentions);

    // An open channel's messages: loaded, a page of history, a live event, a send.
    void channel_messages_changed(const binguschat::ui::ChannelMessagesPtr& messages);

    // Opening or paging failed; messages already shown (from the cache, say) stay.
    void channel_messages_failed(quint64 request, const QString& origin, const QString& channel_id, const QString& message);

    void message_action_failed(quint64 request, const QString& message);

    // `path` is the downloaded file, readable only by this user.
    void attachment_ready(quint64 request, const QString& path);
    void attachment_failed(quint64 request, const QString& message);

    void guild_joined(quint64 request, const QString& origin);
    void guild_join_failed(quint64 request, const QString& message);

    // The guild at `from` says its address is `to`; answer with answer_origin_change.
    void origin_change_requested(quint64 request, const QString& from, const QString& to);

    // The database could not be written; changes may not survive a restart.
    void storage_failed(const QString& message);

    void signed_in(quint64 request, const QString& username, const QString& display_name);

    // The ID server's current view of the account: at startup, then about once a day.
    void account_updated(const QString& username, const QString& display_name);

    // `message` is ready to show to the user.
    void sign_in_failed(quint64 request, const QString& message);

    // The ID session ended (revoked or expired); guild sessions stay until their own deadlines.
    void signed_out(const QString& message);

    // Events were lost while the UI was not draining; views must reload their state.
    void events_dropped(quint64 count);

private:
    void drain();

    std::unique_ptr<core::Core> core_;
};

} // namespace binguschat::ui
