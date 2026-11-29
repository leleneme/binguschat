// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/core.hpp"
#include "binguschat/core/time.hpp"
#include "poll_ranking.hpp"
#include "storage/sqlite.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace binguschat::core::storage {

// The signed-in ID account with its session secret.
struct IdSessionRecord {
    std::string session_id;
    std::string token;
    WallTime expires_at;
    Account account;
};

// A guild session with its secret, and how it is polled in the background.
struct GuildRecord {
    std::string session_id;
    std::string token;
    Guild guild;
    detail::PollStats poll { };

    // The guild's state as last saved, marked cached; only set when loading.
    std::shared_ptr<const GuildState> state = nullptr;
};

// Whose guilds and messages are stored, which outlives the ID session.
struct AccountOwner {
    std::string id;
    std::string issuer;
};

// Everything restored at startup.
struct StoredState {
    std::optional<IdSessionRecord> id_session;
    std::optional<AccountOwner> owner;
    std::vector<GuildRecord> guilds;
    std::vector<Setting> settings;

    // Oldest first.
    std::vector<PendingMessage> pending;
    std::vector<Draft> drafts;
};

// The client's tables, over one migrated database. Secrets are stored in plain text for now;
// keychain storage comes later (client spec §6).
class Store {
public:
    static DbResult<Store> open(const std::filesystem::path& path);
    static DbResult<Store> open_in_memory();

    DbResult<StoredState> load();

    // Replaces the ID session. Signing in as a different account removes the guild sessions, unsent
    // messages and drafts that belonged to the previous one, in the same transaction.
    DbResult<void> save_id_session(const IdSessionRecord& session);

    // Inserts the guild, or replaces the session of the same guild already stored under its canonical
    // origin. Polling statistics are written only for a new guild (or a different guild at that
    // origin); save_poll_stats updates them.
    DbResult<void> save_guild(const GuildRecord& record);

    // Updates the polling statistics of a stored guild; nothing happens if it was removed.
    DbResult<void> save_poll_stats(std::string_view origin, const detail::PollStats& stats);

    // Forgets the ID session but keeps guild sessions: they stay valid until their own deadlines.
    DbResult<void> clear_id_session();

    // The ID session and all of the account's data; settings stay.
    DbResult<void> forget_account();

    DbResult<void> remove_guild(std::string_view origin);

    DbResult<void> save_setting(std::string_view key, std::string_view value);

    // Replaces the saved state of a stored guild; nothing happens if that guild was removed or
    // replaced by another at its origin.
    DbResult<void> save_guild_state(const GuildState& state);

    // Inserts or replaces an unsent message.
    DbResult<void> save_pending(const PendingMessage& message);
    DbResult<void> remove_pending(std::string_view client_message_id);

    // Empty content removes the draft.
    DbResult<void> save_draft(const Draft& draft);

    // Adds or updates cached messages of one guild (a message is replaced only by a newer revision),
    // then keeps at most MAX_CACHED_PER_CHANNEL of the newest per channel touched. Returns the IDs of
    // attachments the replaced copies had and the new ones no longer do (a deleted message's).
    DbResult<std::vector<std::string>> cache_messages(std::string_view origin, const std::vector<Message>& messages);

    // The newest `limit` cached messages of a channel, oldest first, and whether older ones are cached.
    DbResult<std::pair<std::vector<Message>, bool>> cached_messages(std::string_view origin, std::string_view channel_id, int limit);

    static constexpr int MAX_CACHED_PER_CHANNEL = 500;

private:
    explicit Store(Database database) noexcept;

    static DbResult<Store> migrated(DbResult<Database> database);

    Database database_;
};

} // namespace binguschat::core::storage
