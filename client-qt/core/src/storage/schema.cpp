// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "storage/schema.hpp"

#include <array>
#include <format>
#include <string_view>

namespace binguschat::core::storage {

namespace {

    // Append only: a released migration never changes. Times are Unix milliseconds (UTC).
    constexpr std::array MIGRATIONS = {
        std::string_view { R"sql(
            CREATE TABLE settings (
                key TEXT PRIMARY KEY,
                value TEXT NOT NULL
            ) STRICT;

            -- The signed-in ID account and its session; at most one row.
            CREATE TABLE id_session (
                singleton INTEGER PRIMARY KEY CHECK (singleton = 1),
                issuer TEXT NOT NULL,
                account_id TEXT NOT NULL,
                username TEXT NOT NULL,
                display_name TEXT NOT NULL,
                email_verified INTEGER NOT NULL,
                session_id TEXT NOT NULL,
                token TEXT NOT NULL,
                expires_at INTEGER NOT NULL
            ) STRICT;

            -- Guild sessions, by canonical origin. They belong to the account in id_session.
            CREATE TABLE guilds (
                origin TEXT PRIMARY KEY,
                guild_id TEXT NOT NULL,
                member_id TEXT NOT NULL,
                session_id TEXT NOT NULL,
                token TEXT NOT NULL,
                idle_expires_at INTEGER NOT NULL,
                identity_revalidate_at INTEGER NOT NULL,
                identity_hard_expires_at INTEGER NOT NULL,
                revalidation_due INTEGER NOT NULL
            ) STRICT;
        )sql" },

        // Background polling (client spec §7): cursors, ranking statistics and tier per guild.
        // Decayed counts are stored with the time they were last updated.
        std::string_view { R"sql(
            ALTER TABLE guilds ADD COLUMN state_cursor TEXT;
            ALTER TABLE guilds ADD COLUMN poll_cursor TEXT;
            ALTER TABLE guilds ADD COLUMN activity REAL NOT NULL DEFAULT 0;
            ALTER TABLE guilds ADD COLUMN activity_at INTEGER NOT NULL DEFAULT 0;
            ALTER TABLE guilds ADD COLUMN relevance REAL NOT NULL DEFAULT 0;
            ALTER TABLE guilds ADD COLUMN relevance_at INTEGER NOT NULL DEFAULT 0;
            ALTER TABLE guilds ADD COLUMN last_viewed_at INTEGER;
            ALTER TABLE guilds ADD COLUMN last_concerning_at INTEGER;
            ALTER TABLE guilds ADD COLUMN poll_tier TEXT NOT NULL DEFAULT 'warm'
                CHECK (poll_tier IN ('warm', 'normal', 'quiet', 'cold'));
        )sql" },

        // Messages not delivered yet, and drafts (client spec §8). Not tied to the guild
        // rows: they outlive a lost session, so joining again can still send them.
        std::string_view { R"sql(
            CREATE TABLE outbox (
                client_message_id TEXT PRIMARY KEY,
                origin TEXT NOT NULL,
                channel_id TEXT NOT NULL,
                content TEXT NOT NULL,
                created_at INTEGER NOT NULL,
                failed INTEGER NOT NULL,
                attempts INTEGER NOT NULL,
                failure_code TEXT NOT NULL,
                failure_message TEXT NOT NULL
            ) STRICT;

            CREATE INDEX outbox_order ON outbox (created_at);

            CREATE TABLE drafts (
                origin TEXT NOT NULL,
                channel_id TEXT NOT NULL,
                content TEXT NOT NULL,
                PRIMARY KEY (origin, channel_id)
            ) STRICT;
        )sql" },

        // Files attached to unsent messages, and recent history of channels the user opened, so a
        // channel shows at once (and offline) while the guild is asked for the latest.
        std::string_view { R"sql(
            ALTER TABLE outbox ADD COLUMN attachments TEXT NOT NULL DEFAULT '[]';

            CREATE TABLE message_cache (
                origin TEXT NOT NULL,
                channel_id TEXT NOT NULL,
                id TEXT NOT NULL,
                cursor INTEGER NOT NULL,
                revision INTEGER NOT NULL,
                data TEXT NOT NULL,
                PRIMARY KEY (origin, id)
            ) STRICT;

            CREATE INDEX message_cache_order ON message_cache (origin, channel_id, cursor);
        )sql" },

        // Version 5: each guild's last loaded state (channels, roles, members), as JSON.
        std::string_view { R"sql(
            CREATE TABLE guild_state (
                origin TEXT PRIMARY KEY,
                guild_id TEXT NOT NULL,
                data TEXT NOT NULL
            ) STRICT;
        )sql" },

        // Version 6: the rest of the account for the settings window: public profile (bio, avatar
        // URL, version) and the private email. Filled in by the next GET /api/v1/me.
        std::string_view { R"sql(
            ALTER TABLE id_session ADD COLUMN bio TEXT NOT NULL DEFAULT '';
            ALTER TABLE id_session ADD COLUMN avatar TEXT;
            ALTER TABLE id_session ADD COLUMN profile_version INTEGER NOT NULL DEFAULT 0;
            ALTER TABLE id_session ADD COLUMN email TEXT NOT NULL DEFAULT '';
            ALTER TABLE id_session ADD COLUMN activation_pending INTEGER NOT NULL DEFAULT 0;
        )sql" },

        // Version 7: the account the guild sessions, unsent messages and drafts belong to. Unlike
        // id_session it stays when the ID session ends, so the next sign-in can tell whether it is
        // the same account.
        std::string_view { R"sql(
            CREATE TABLE account_owner (
                singleton INTEGER PRIMARY KEY CHECK (singleton = 1),
                issuer TEXT NOT NULL,
                account_id TEXT NOT NULL
            ) STRICT;

            INSERT INTO account_owner (singleton, issuer, account_id) SELECT 1, issuer, account_id FROM id_session;
        )sql" },

        // Version 8: the message an unsent message replies to.
        std::string_view { R"sql(
            ALTER TABLE outbox ADD COLUMN reply_to_id TEXT;
        )sql" },

        // Version 9: how loud each user plays for this client, in percent. A user is the ID issuer
        // and subject, whichever guild they are met in; users at the default have no row.
        std::string_view { R"sql(
            CREATE TABLE member_volume (
                issuer TEXT NOT NULL,
                subject TEXT NOT NULL,
                percent INTEGER NOT NULL CHECK (percent BETWEEN 0 AND 200 AND percent <> 100),
                PRIMARY KEY (issuer, subject)
            ) STRICT;
        )sql" },
    };

    DbResult<int> user_version(Database& database)
    {
        auto statement = database.prepare("PRAGMA user_version");

        if (!statement) {
            return std::unexpected { std::move(statement.error()) };
        }

        if (auto row = statement->step(); !row || !*row) {
            return std::unexpected { row ? DbError { 0, "PRAGMA user_version returned no row" } : std::move(row.error()) };
        }

        return static_cast<int>(statement->column_int(0));
    }

} // namespace

int schema_version() noexcept
{
    return static_cast<int>(MIGRATIONS.size());
}

DbResult<void> migrate(Database& database)
{
    auto version = user_version(database);

    if (!version) {
        return std::unexpected { std::move(version.error()) };
    }

    if (*version > schema_version()) {
        return std::unexpected { DbError { 0,
            std::format("the database has schema version {}, newer than this client's {}", *version, schema_version()) } };
    }

    for (int next = *version; next < schema_version(); ++next) {
        auto transaction = Transaction::begin(database);

        if (!transaction) {
            return std::unexpected { std::move(transaction.error()) };
        }

        auto migrated = database.execute(MIGRATIONS[static_cast<std::size_t>(next)]);

        if (migrated) {
            migrated = database.execute(std::format("PRAGMA user_version = {}", next + 1));
        }

        if (migrated) {
            migrated = transaction->commit();
        }

        if (!migrated) {
            return migrated;
        }
    }

    return { };
}

} // namespace binguschat::core::storage
