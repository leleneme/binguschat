// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "storage/store.hpp"

#include "storage/schema.hpp"

#include <chrono>
#include <format>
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

    std::optional<std::int64_t> to_db(const std::optional<WallTime>& time)
    {
        return time ? std::optional { to_db(*time) } : std::nullopt;
    }

    std::optional<std::string> optional_text(const Statement& statement, int index)
    {
        return statement.column_is_null(index) ? std::nullopt : std::optional { statement.column_text(index) };
    }

    std::optional<WallTime> optional_time(const Statement& statement, int index)
    {
        return statement.column_is_null(index) ? std::nullopt : std::optional { from_db(statement.column_int(index)) };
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
               identity_hard_expires_at, revalidation_due, state_cursor, poll_cursor, activity, activity_at,
               relevance, relevance_at, last_viewed_at, last_concerning_at, poll_tier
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
            .poll = detail::PollStats {
                .state_cursor = optional_text(*guilds, 9),
                .poll_cursor = optional_text(*guilds, 10),
                .activity = { .value = guilds->column_double(11), .updated_at = from_db(guilds->column_int(12)) },
                .relevance = { .value = guilds->column_double(13), .updated_at = from_db(guilds->column_int(14)) },
                .last_viewed = optional_time(*guilds, 15),
                .last_concerning = optional_time(*guilds, 16),
                .tier = detail::poll_tier_from(guilds->column_text(17)).value_or(detail::PollTier::WARM),
            },
        });
    }

    auto pending = database_.prepare(R"sql(
        SELECT client_message_id, origin, channel_id, content, created_at, failed, attempts, failure_code, failure_message
        FROM outbox ORDER BY created_at, rowid)sql");

    if (!pending) {
        return failed(pending);
    }

    while (true) {
        auto row = pending->step();

        if (!row) {
            return failed(row);
        }

        if (!*row) {
            break;
        }

        state.pending.push_back(PendingMessage {
            .client_message_id = pending->column_text(0),
            .origin = pending->column_text(1),
            .channel_id = pending->column_text(2),
            .content = pending->column_text(3),
            .created_at = from_db(pending->column_int(4)),
            .state = pending->column_bool(5) ? PendingState::FAILED : PendingState::SENDING,
            .attempts = static_cast<int>(pending->column_int(6)),
            .failure_code = pending->column_text(7),
            .failure_message = pending->column_text(8),
        });
    }

    auto drafts = database_.prepare("SELECT origin, channel_id, content FROM drafts ORDER BY origin, channel_id");

    if (!drafts) {
        return failed(drafts);
    }

    while (true) {
        auto row = drafts->step();

        if (!row) {
            return failed(row);
        }

        if (!*row) {
            break;
        }

        state.drafts.push_back(Draft { .origin = drafts->column_text(0), .channel_id = drafts->column_text(1), .content = drafts->column_text(2) });
    }

    return state;
}

DbResult<void> Store::save_id_session(const IdSessionRecord& session)
{
    auto transaction = Transaction::begin(database_);

    if (!transaction) {
        return failed(transaction);
    }

    // Guild sessions, unsent messages and drafts are the previous account's if the account changed
    // (or the issuer did).
    for (std::string_view table : { "guilds", "outbox", "drafts" }) {
        auto cleared = database_.run(std::format(R"sql(
            DELETE FROM {}
            WHERE EXISTS (SELECT 1 FROM id_session WHERE account_id <> ?1 OR issuer <> ?2))sql", table),
            session.account.id, session.account.issuer);

        if (!cleared) {
            return cleared;
        }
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
    const detail::PollStats& poll = record.poll;
    auto transaction = Transaction::begin(database_);

    if (!transaction) {
        return failed(transaction);
    }

    // A different guild under the same origin is a new guild: its predecessor's statistics do not apply.
    auto replaced = database_.run("DELETE FROM guilds WHERE origin = ? AND guild_id <> ?", guild.origin, guild.id);

    if (!replaced) {
        return replaced;
    }

    auto saved = database_.run(R"sql(
        INSERT INTO guilds
            (origin, guild_id, member_id, session_id, token, idle_expires_at, identity_revalidate_at,
             identity_hard_expires_at, revalidation_due, state_cursor, poll_cursor, activity, activity_at,
             relevance, relevance_at, last_viewed_at, last_concerning_at, poll_tier)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT (origin) DO UPDATE SET
            member_id = excluded.member_id, session_id = excluded.session_id, token = excluded.token,
            idle_expires_at = excluded.idle_expires_at, identity_revalidate_at = excluded.identity_revalidate_at,
            identity_hard_expires_at = excluded.identity_hard_expires_at, revalidation_due = excluded.revalidation_due)sql",
        guild.origin, guild.id, guild.member_id, record.session_id, record.token, to_db(guild.idle_expires_at),
        to_db(guild.identity_revalidate_at), to_db(guild.identity_hard_expires_at), guild.revalidation_due,
        poll.state_cursor, poll.poll_cursor, poll.activity.value, to_db(poll.activity.updated_at), poll.relevance.value,
        to_db(poll.relevance.updated_at), to_db(poll.last_viewed), to_db(poll.last_concerning),
        std::string_view { to_string(poll.tier) });

    if (!saved) {
        return saved;
    }

    return transaction->commit();
}

DbResult<void> Store::save_poll_stats(std::string_view origin, const detail::PollStats& stats)
{
    return database_.run(R"sql(
        UPDATE guilds SET state_cursor = ?, poll_cursor = ?, activity = ?, activity_at = ?, relevance = ?,
            relevance_at = ?, last_viewed_at = ?, last_concerning_at = ?, poll_tier = ?
        WHERE origin = ?)sql",
        stats.state_cursor, stats.poll_cursor, stats.activity.value, to_db(stats.activity.updated_at), stats.relevance.value,
        to_db(stats.relevance.updated_at), to_db(stats.last_viewed), to_db(stats.last_concerning),
        std::string_view { to_string(stats.tier) }, origin);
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

DbResult<void> Store::save_pending(const PendingMessage& message)
{
    return database_.run(R"sql(
        INSERT OR REPLACE INTO outbox
            (client_message_id, origin, channel_id, content, created_at, failed, attempts, failure_code, failure_message)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?))sql",
        message.client_message_id, message.origin, message.channel_id, message.content, to_db(message.created_at),
        message.state == PendingState::FAILED, std::int64_t { message.attempts }, message.failure_code, message.failure_message);
}

DbResult<void> Store::remove_pending(std::string_view client_message_id)
{
    return database_.run("DELETE FROM outbox WHERE client_message_id = ?", client_message_id);
}

DbResult<void> Store::save_draft(const Draft& draft)
{
    if (draft.content.empty()) {
        return database_.run("DELETE FROM drafts WHERE origin = ? AND channel_id = ?", draft.origin, draft.channel_id);
    }

    return database_.run("INSERT OR REPLACE INTO drafts (origin, channel_id, content) VALUES (?, ?, ?)", draft.origin, draft.channel_id,
        draft.content);
}

} // namespace binguschat::core::storage
