// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "storage/store.hpp"

#include "storage/schema.hpp"

#include <chrono>
#include <cstdint>
#include <utility>

namespace binguschat::core::storage {

namespace {

    std::int64_t to_db(WallTime time)
    {
        return std::int64_t { time.time_since_epoch().count() };
    }

    WallTime from_db(std::int64_t milliseconds)
    {
        return WallTime { std::chrono::milliseconds { milliseconds } };
    }

    template <typename T>
    std::unexpected<DbError> failed(DbResult<T>& result)
    {
        return std::unexpected { std::move(result.error()) };
    }

} // namespace

Store::Store(Database database) noexcept
    : database_ { std::move(database) }
{
}

DbResult<Store> Store::open(const std::filesystem::path& path)
{
    return migrated(Database::open(path));
}

DbResult<Store> Store::open_in_memory()
{
    return migrated(Database::open_in_memory());
}

DbResult<Store> Store::migrated(DbResult<Database> database)
{
    if (!database) {
        return failed(database);
    }

    if (auto done = migrate(*database); !done) {
        return failed(done);
    }

    return Store { std::move(*database) };
}

DbResult<StoredState> Store::load()
{
    StoredState state;

    auto settings = database_.prepare("SELECT key, value FROM settings ORDER BY key");

    if (!settings) {
        return failed(settings);
    }

    while (true) {
        auto row = settings->step();

        if (!row) {
            return failed(row);
        }

        if (!*row) {
            break;
        }

        state.settings.push_back({ settings->column_text(0), settings->column_text(1) });
    }

    auto session = database_.prepare(R"sql(
        SELECT issuer, account_id, username, display_name, email_verified, session_id, token, expires_at
        FROM id_session)sql");

    if (!session) {
        return failed(session);
    }

    if (auto row = session->step(); !row) {
        return failed(row);
    } else if (*row) {
        state.id_session = IdSessionRecord {
            .session_id = session->column_text(5),
            .token = session->column_text(6),
            .expires_at = from_db(session->column_int(7)),
            .account = Account {
                .id = session->column_text(1),
                .issuer = session->column_text(0),
                .username = session->column_text(2),
                .display_name = session->column_text(3),
                .email_verified = session->column_bool(4),
            },
        };
    }

    auto guilds = database_.prepare(R"sql(
        SELECT origin, guild_id, member_id, session_id, token, idle_expires_at, identity_revalidate_at,
               identity_hard_expires_at, revalidation_due
        FROM guilds ORDER BY origin)sql");

    if (!guilds) {
        return failed(guilds);
    }

    while (true) {
        auto row = guilds->step();

        if (!row) {
            return failed(row);
        }

        if (!*row) {
            break;
        }

        state.guilds.push_back(GuildRecord {
            .session_id = guilds->column_text(3),
            .token = guilds->column_text(4),
            .guild = Guild {
                .id = guilds->column_text(1),
                .origin = guilds->column_text(0),
                .member_id = guilds->column_text(2),
                .idle_expires_at = from_db(guilds->column_int(5)),
                .identity_revalidate_at = from_db(guilds->column_int(6)),
                .identity_hard_expires_at = from_db(guilds->column_int(7)),
                .revalidation_due = guilds->column_bool(8),
            },
        });
    }

    return state;
}

DbResult<void> Store::save_id_session(const IdSessionRecord& session)
{
    auto transaction = Transaction::begin(database_);

    if (!transaction) {
        return failed(transaction);
    }

    // Guild sessions are the previous account's if the account changed (or the issuer did).
    auto cleared = database_.run(R"sql(
        DELETE FROM guilds
        WHERE EXISTS (SELECT 1 FROM id_session WHERE account_id <> ?1 OR issuer <> ?2))sql",
        session.account.id, session.account.issuer);

    if (!cleared) {
        return cleared;
    }

    auto saved = database_.run(R"sql(
        INSERT OR REPLACE INTO id_session
            (singleton, issuer, account_id, username, display_name, email_verified, session_id, token, expires_at)
        VALUES (1, ?, ?, ?, ?, ?, ?, ?, ?))sql",
        session.account.issuer, session.account.id, session.account.username, session.account.display_name,
        session.account.email_verified, session.session_id, session.token, to_db(session.expires_at));

    if (!saved) {
        return saved;
    }

    return transaction->commit();
}

DbResult<void> Store::save_guild(const GuildRecord& record)
{
    const Guild& guild = record.guild;

    return database_.run(R"sql(
        INSERT OR REPLACE INTO guilds
            (origin, guild_id, member_id, session_id, token, idle_expires_at, identity_revalidate_at,
             identity_hard_expires_at, revalidation_due)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?))sql",
        guild.origin, guild.id, guild.member_id, record.session_id, record.token, to_db(guild.idle_expires_at),
        to_db(guild.identity_revalidate_at), to_db(guild.identity_hard_expires_at), guild.revalidation_due);
}

DbResult<void> Store::clear_id_session()
{
    return database_.run("DELETE FROM id_session");
}

DbResult<void> Store::remove_guild(std::string_view origin)
{
    return database_.run("DELETE FROM guilds WHERE origin = ?", origin);
}

DbResult<void> Store::save_setting(std::string_view key, std::string_view value)
{
    return database_.run("INSERT OR REPLACE INTO settings (key, value) VALUES (?, ?)", key, value);
}

} // namespace binguschat::core::storage
