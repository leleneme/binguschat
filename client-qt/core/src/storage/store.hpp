// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/core.hpp"
#include "binguschat/core/time.hpp"
#include "storage/sqlite.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace binguschat::core::storage {

// The signed-in ID account with its session secret.
struct IdSessionRecord {
    std::string session_id;
    std::string token;
    WallTime expires_at;
    Account account;
};

// A guild session with its secret.
struct GuildRecord {
    std::string session_id;
    std::string token;
    Guild guild;
};

// Everything restored at startup.
struct StoredState {
    std::optional<IdSessionRecord> id_session;
    std::vector<GuildRecord> guilds;
    std::vector<Setting> settings;
};

// The client's tables, over one migrated database. Secrets are stored in plain text for now;
// keychain storage comes later (client spec §6).
class Store {
public:
    static DbResult<Store> open(const std::filesystem::path& path);
    static DbResult<Store> open_in_memory();

    DbResult<StoredState> load();

    // Replaces the ID session. Signing in as a different account removes the guild sessions that
    // belonged to the previous one, in the same transaction.
    DbResult<void> save_id_session(const IdSessionRecord& session);

    // Inserts or replaces the guild session for its canonical origin.
    DbResult<void> save_guild(const GuildRecord& record);

    // Forgets the ID session but keeps guild sessions: they stay valid until their own deadlines.
    DbResult<void> clear_id_session();

    DbResult<void> remove_guild(std::string_view origin);

    DbResult<void> save_setting(std::string_view key, std::string_view value);

private:
    explicit Store(Database database) noexcept;

    static DbResult<Store> migrated(DbResult<Database> database);

    Database database_;
};

} // namespace binguschat::core::storage
