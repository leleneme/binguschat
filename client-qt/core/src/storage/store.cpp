// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "storage/store.hpp"

#include "cache.hpp"
#include "net/json.hpp"
#include "path_text.hpp"
#include "storage/schema.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <cstdint>
#include <utility>

// JSON shapes of what the store keeps as text. Named, not anonymous: Glaze reflects them.
namespace binguschat::core::storage::stored {

struct Attachment {
    std::string path;
    std::string filename;
    std::optional<std::string> attachment_id;
    std::optional<std::string> thumbnail;
};

struct File {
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

struct Embed {
    std::string url;
    std::string site_name;
    std::optional<std::string> title;
    std::optional<std::string> description;
    std::string image_url;
    std::optional<int> image_width;
    std::optional<int> image_height;
    std::string video_url;
    std::optional<std::int64_t> published_at;
};

struct Message {
    std::string id;
    std::string channel_id;
    std::string author_member_id;
    std::string client_message_id;
    std::optional<std::string> content;
    int revision = 0;
    std::string cursor;
    std::int64_t created_at = 0;
    std::optional<std::int64_t> edited_at;
    bool deleted = false;
    std::vector<File> attachments;
    std::vector<std::string> mentions;
    std::optional<core::ReplyPreview> reply_to;

    // Absent from messages cached before reactions.
    std::optional<std::vector<core::Reaction>> reactions;

    // Absent from messages cached before pins and system entries.
    std::optional<bool> pinned;
    std::optional<std::string> kind;

    // Absent from messages cached before link previews.
    std::optional<std::vector<Embed>> embeds;
};

// Guild state: only members hold times, so everything else is stored as the public types.
struct Member {
    std::string id;
    std::string issuer;
    std::string subject;
    std::optional<std::string> username;
    std::optional<std::string> display_name;
    std::optional<std::string> bio;
    std::optional<std::string> avatar;
    std::int64_t profile_version = 0;
    std::optional<std::int64_t> joined_at;
    bool is_owner = false;
    std::vector<std::string> role_ids;
};

struct GuildState {
    std::string origin;
    std::string guild_id;
    std::string name;
    std::string membership_mode;
    std::optional<std::string> owner_member_id;
    std::optional<std::string> icon_hash;
    Member self;
    core::GuildPermissions permissions;
    int top_role_position = 0;
    std::vector<core::Channel> channels;
    std::vector<core::Role> roles;
    std::vector<core::Emoji> emojis;
    std::vector<Member> members;
    bool members_complete = true;
    std::string cursor;
};

} // namespace binguschat::core::storage::stored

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

    std::filesystem::path text_path(const std::string& text)
    {
        return std::filesystem::path { std::u8string { text.begin(), text.end() } };
    }

    std::string attachments_json(const std::vector<PendingAttachment>& attachments)
    {
        std::vector<stored::Attachment> rows;

        for (const auto& attachment : attachments) {
            rows.push_back({ path_text(attachment.path), attachment.filename, attachment.attachment_id,
                attachment.thumbnail.empty() ? std::nullopt : std::optional { path_text(attachment.thumbnail) } });
        }

        return net::to_json(rows);
    }

    std::vector<PendingAttachment> attachments_from(const std::string& json)
    {
        std::vector<PendingAttachment> attachments;

        // An unreadable column loses the files, not the message.
        if (auto rows = net::parse_json<std::vector<stored::Attachment>>(json)) {
            for (auto& row : *rows) {
                attachments.push_back({ text_path(row.path), std::move(row.filename), std::move(row.attachment_id), text_path(row.thumbnail.value_or("")) });
            }
        }

        return attachments;
    }

    std::string message_json(const Message& message)
    {
        stored::Message row {
            .id = message.id,
            .channel_id = message.channel_id,
            .author_member_id = message.author_member_id,
            .client_message_id = message.client_message_id,
            .content = message.content,
            .revision = message.revision,
            .cursor = message.cursor,
            .created_at = to_db(message.created_at),
            .edited_at = to_db(message.edited_at),
            .deleted = message.deleted,
            .attachments = { },
            .mentions = message.mentions,
            .reply_to = message.reply_to,
            .reactions = message.reactions,
            .pinned = message.pinned,
            .kind = message.kind,
            .embeds = { },
        };

        for (const auto& file : message.attachments) {
            row.attachments.push_back({ file.id, file.filename, file.size, file.url, file.width, file.height, file.content_type, file.hash, file.thumbnail_hash });
        }

        if (!message.embeds.empty()) {
            auto& embeds = row.embeds.emplace();

            for (const auto& embed : message.embeds) {
                embeds.push_back({ embed.url, embed.site_name, embed.title, embed.description, embed.image_url, embed.image_width, embed.image_height,
                    embed.video_url, to_db(embed.published_at) });
            }
        }

        return net::to_json(row);
    }

    std::optional<Message> message_from(const std::string& json)
    {
        auto row = net::parse_json<stored::Message>(json);

        if (!row) {
            return std::nullopt;
        }

        Message message {
            .id = std::move(row->id),
            .channel_id = std::move(row->channel_id),
            .author_member_id = std::move(row->author_member_id),
            .client_message_id = std::move(row->client_message_id),
            .content = std::move(row->content),
            .revision = row->revision,
            .cursor = std::move(row->cursor),
            .created_at = from_db(row->created_at),
            .edited_at = row->edited_at ? std::optional { from_db(*row->edited_at) } : std::nullopt,
            .deleted = row->deleted,
            .attachments = { },
            .mentions = std::move(row->mentions),
            .reply_to = std::move(row->reply_to),
            .reactions = std::move(row->reactions).value_or(std::vector<Reaction> { }),
            .pinned = row->pinned.value_or(false),
            .kind = std::move(row->kind).value_or(std::string { MESSAGE_KIND_DEFAULT }),
        };

        for (auto& file : row->attachments) {
            message.attachments.push_back({ std::move(file.id), std::move(file.filename), file.size, std::move(file.url), file.width, file.height,
                std::move(file.content_type), std::move(file.hash), std::move(file.thumbnail_hash) });
        }

        for (auto& embed : std::move(row->embeds).value_or(std::vector<stored::Embed> { })) {
            message.embeds.push_back({ std::move(embed.url), std::move(embed.site_name), std::move(embed.title), std::move(embed.description),
                std::move(embed.image_url), embed.image_width, embed.image_height, std::move(embed.video_url),
                embed.published_at ? std::optional { from_db(*embed.published_at) } : std::nullopt });
        }

        return message;
    }

    stored::Member member_row(const Member& member)
    {
        return stored::Member {
            .id = member.id,
            .issuer = member.issuer,
            .subject = member.subject,
            .username = member.username,
            .display_name = member.display_name,
            .bio = member.bio,
            .avatar = member.avatar,
            .profile_version = member.profile_version,
            .joined_at = to_db(member.joined_at),
            .is_owner = member.is_owner,
            .role_ids = member.role_ids,
        };
    }

    Member member_from(stored::Member&& row)
    {
        return Member {
            .id = std::move(row.id),
            .issuer = std::move(row.issuer),
            .subject = std::move(row.subject),
            .username = std::move(row.username),
            .display_name = std::move(row.display_name),
            .bio = std::move(row.bio),
            .avatar = std::move(row.avatar),
            .profile_version = row.profile_version,
            .joined_at = row.joined_at ? std::optional { from_db(*row.joined_at) } : std::nullopt,
            .is_owner = row.is_owner,
            .role_ids = std::move(row.role_ids),
        };
    }

    std::string state_json(const GuildState& state)
    {
        stored::GuildState row {
            .origin = state.origin,
            .guild_id = state.guild_id,
            .name = state.name,
            .membership_mode = state.membership_mode,
            .owner_member_id = state.owner_member_id,
            .icon_hash = state.icon_hash,
            .self = member_row(state.self),
            .permissions = state.permissions,
            .top_role_position = state.top_role_position,
            .channels = state.channels,
            .roles = state.roles,
            .emojis = state.emojis,
            .members = { },
            .members_complete = state.members_complete,
            .cursor = state.cursor,
        };

        for (const auto& member : state.members) {
            row.members.push_back(member_row(member));
        }

        return net::to_json(row);
    }

    // The saved state of the guild stored at `origin` with `guild_id`, marked cached. A state that
    // cannot be read is only a cache: the guild loads it again.
    std::shared_ptr<const GuildState> state_from(const std::string& json, const std::string& origin, const std::string& guild_id)
    {
        auto row = net::parse_json<stored::GuildState>(json);

        if (!row || row->origin != origin || row->guild_id != guild_id) {
            return nullptr;
        }

        auto state = std::make_shared<GuildState>(GuildState {
            .origin = std::move(row->origin),
            .guild_id = std::move(row->guild_id),
            .name = std::move(row->name),
            .membership_mode = std::move(row->membership_mode),
            .owner_member_id = std::move(row->owner_member_id),
            .icon_hash = std::move(row->icon_hash),
            .self = member_from(std::move(row->self)),
            .permissions = row->permissions,
            .top_role_position = row->top_role_position,
            .channels = std::move(row->channels),
            .roles = std::move(row->roles),
            .emojis = std::move(row->emojis),
            .members = { },
            .members_complete = row->members_complete,
            .cursor = std::move(row->cursor),
            .cached = true,
        });

        for (auto& member : row->members) {
            state->members.push_back(member_from(std::move(member)));
        }

        return state;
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

    auto volumes = database_.prepare("SELECT issuer, subject, percent FROM member_volume ORDER BY issuer, subject");

    if (!volumes) {
        return failed(volumes);
    }

    while (true) {
        auto row = volumes->step();

        if (!row) {
            return failed(row);
        }

        if (!*row) {
            break;
        }

        state.member_volumes.push_back({ volumes->column_text(0), volumes->column_text(1), static_cast<int>(volumes->column_int(2)) });
    }

    auto session = database_.prepare(R"sql(
        SELECT issuer, account_id, username, display_name, email_verified, session_id, token, expires_at,
            bio, avatar, profile_version, email, activation_pending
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
                .bio = session->column_text(8),
                .avatar = optional_text(*session, 9),
                .profile_version = session->column_int(10),
                .email = session->column_text(11),
                .activation_pending = session->column_bool(12),
                .avatar_file = std::nullopt,
            },
        };
    }

    auto owner = database_.prepare("SELECT account_id, issuer FROM account_owner");

    if (!owner) {
        return failed(owner);
    }

    if (auto row = owner->step(); !row) {
        return failed(row);
    } else if (*row) {
        state.owner = AccountOwner { .id = owner->column_text(0), .issuer = owner->column_text(1) };
    }

    auto guilds = database_.prepare(R"sql(
        SELECT origin, guild_id, member_id, session_id, token, idle_expires_at, identity_revalidate_at,
               identity_hard_expires_at, revalidation_due, state_cursor, poll_cursor, activity, activity_at,
               relevance, relevance_at, last_viewed_at, last_concerning_at, poll_tier, guild_state.data
        FROM guilds LEFT JOIN guild_state USING (origin, guild_id) ORDER BY origin)sql");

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
            .state = guilds->column_is_null(18) ? nullptr : state_from(guilds->column_text(18), guilds->column_text(0), guilds->column_text(1)),
        });
    }

    auto pending = database_.prepare(R"sql(
        SELECT client_message_id, origin, channel_id, content, created_at, failed, attempts, failure_code, failure_message, attachments,
            reply_to_id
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
            .attachments = attachments_from(pending->column_text(9)),
            .reply_to_id = optional_text(*pending, 10),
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
    // (or the issuer did), even when its session ended before.
    for (std::string_view table : { "guilds", "guild_state", "outbox", "drafts", "message_cache" }) {
        auto cleared = database_.run(std::format(R"sql(
            DELETE FROM {}
            WHERE EXISTS (SELECT 1 FROM account_owner WHERE account_id <> ?1 OR issuer <> ?2))sql", table),
            session.account.id, session.account.issuer);

        if (!cleared) {
            return cleared;
        }
    }

    auto owned = database_.run("INSERT OR REPLACE INTO account_owner (singleton, issuer, account_id) VALUES (1, ?, ?)",
        session.account.issuer, session.account.id);

    if (!owned) {
        return owned;
    }

    auto saved = database_.run(R"sql(
        INSERT OR REPLACE INTO id_session
            (singleton, issuer, account_id, username, display_name, email_verified, session_id, token, expires_at,
             bio, avatar, profile_version, email, activation_pending)
        VALUES (1, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?))sql",
        session.account.issuer, session.account.id, session.account.username, session.account.display_name,
        session.account.email_verified, session.session_id, session.token, to_db(session.expires_at), session.account.bio,
        session.account.avatar, session.account.profile_version, session.account.email, session.account.activation_pending);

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
    for (std::string_view table : { "guilds", "guild_state" }) {
        auto replaced = database_.run(std::format("DELETE FROM {} WHERE origin = ? AND guild_id <> ?", table), guild.origin, guild.id);

        if (!replaced) {
            return replaced;
        }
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

DbResult<void> Store::forget_account()
{
    auto transaction = Transaction::begin(database_);

    if (!transaction) {
        return failed(transaction);
    }

    for (std::string_view table : { "id_session", "account_owner", "guilds", "guild_state", "outbox", "drafts", "message_cache" }) {
        if (auto cleared = database_.run(std::format("DELETE FROM {}", table)); !cleared) {
            return cleared;
        }
    }

    return transaction->commit();
}

DbResult<void> Store::remove_guild(std::string_view origin)
{
    // Unsent messages and drafts stay: joining again can still send them. Cached state and history go.
    auto transaction = Transaction::begin(database_);

    if (!transaction) {
        return failed(transaction);
    }

    for (std::string_view table : { "guilds", "guild_state", "message_cache" }) {
        if (auto removed = database_.run(std::format("DELETE FROM {} WHERE origin = ?", table), origin); !removed) {
            return removed;
        }
    }

    return transaction->commit();
}

DbResult<void> Store::save_guild_state(const GuildState& state)
{
    return database_.run(R"sql(
        INSERT OR REPLACE INTO guild_state (origin, guild_id, data)
        SELECT ?1, ?2, ?3 WHERE EXISTS (SELECT 1 FROM guilds WHERE origin = ?1 AND guild_id = ?2))sql",
        state.origin, state.guild_id, state_json(state));
}

DbResult<void> Store::save_setting(std::string_view key, std::string_view value)
{
    return database_.run("INSERT OR REPLACE INTO settings (key, value) VALUES (?, ?)", key, value);
}

DbResult<void> Store::save_member_volume(const MemberVolume& volume)
{
    if (volume.percent == DEFAULT_MEMBER_VOLUME) {
        return database_.run("DELETE FROM member_volume WHERE issuer = ? AND subject = ?", volume.issuer, volume.subject);
    }

    return database_.run("INSERT OR REPLACE INTO member_volume (issuer, subject, percent) VALUES (?, ?, ?)", volume.issuer, volume.subject,
        static_cast<std::int64_t>(volume.percent));
}

DbResult<void> Store::save_pending(const PendingMessage& message)
{
    return database_.run(R"sql(
        INSERT OR REPLACE INTO outbox
            (client_message_id, origin, channel_id, content, created_at, failed, attempts, failure_code, failure_message, attachments,
                reply_to_id)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?))sql",
        message.client_message_id, message.origin, message.channel_id, message.content, to_db(message.created_at),
        message.state == PendingState::FAILED, std::int64_t { message.attempts }, message.failure_code, message.failure_message,
        attachments_json(message.attachments), message.reply_to_id);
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

DbResult<std::vector<std::string>> Store::cache_messages(std::string_view origin, const std::vector<Message>& messages)
{
    auto transaction = Transaction::begin(database_);

    if (!transaction) {
        return failed(transaction);
    }

    std::vector<std::string> channels;
    std::vector<Attachment> dropped;

    // The cached copy a newer revision of the message replaces.
    auto replaced_copy = [&](const Message& message) -> DbResult<std::optional<Message>> {
        auto statement = database_.prepare("SELECT revision, data FROM message_cache WHERE origin = ? AND id = ?");

        if (!statement) {
            return failed(statement);
        }

        for (auto bound : { statement->bind(1, origin), statement->bind(2, message.id) }) {
            if (!bound) {
                return std::unexpected { std::move(bound.error()) };
            }
        }

        auto row = statement->step();

        if (!row) {
            return failed(row);
        }

        if (!*row || statement->column_int(0) >= message.revision) {
            return std::nullopt;
        }

        return message_from(statement->column_text(1));
    };

    for (const auto& message : messages) {
        std::int64_t cursor = 0;
        auto [end, error] = std::from_chars(message.cursor.data(), message.cursor.data() + message.cursor.size(), cursor);

        if (error != std::errc { } || end != message.cursor.data() + message.cursor.size()) {
            continue;
        }

        auto replaced = replaced_copy(message);

        if (!replaced) {
            return std::unexpected { std::move(replaced.error()) };
        }

        if (*replaced) {
            for (const auto& attachment : (*replaced)->attachments) {
                if (std::ranges::find(message.attachments, attachment.id, &Attachment::id) == message.attachments.end()) {
                    dropped.push_back(attachment);
                }
            }
        }

        // The same revision replaces the copy too: only its reactions can differ.
        auto saved = database_.run(R"sql(
            INSERT INTO message_cache (origin, channel_id, id, cursor, revision, data) VALUES (?, ?, ?, ?, ?, ?)
            ON CONFLICT (origin, id) DO UPDATE SET revision = excluded.revision, data = excluded.data
            WHERE excluded.revision >= message_cache.revision)sql",
            origin, message.channel_id, message.id, cursor, std::int64_t { message.revision }, message_json(message));

        if (!saved) {
            return std::unexpected { std::move(saved.error()) };
        }

        if (std::ranges::find(channels, message.channel_id) == channels.end()) {
            channels.push_back(message.channel_id);
        }
    }

    for (const auto& channel : channels) {
        auto pruned = database_.run(R"sql(
            DELETE FROM message_cache WHERE origin = ?1 AND channel_id = ?2 AND cursor < (
                SELECT cursor FROM message_cache WHERE origin = ?1 AND channel_id = ?2
                ORDER BY cursor DESC LIMIT 1 OFFSET ?3))sql",
            origin, channel, std::int64_t { MAX_CACHED_PER_CHANNEL - 1 });

        if (!pruned) {
            return std::unexpected { std::move(pruned.error()) };
        }
    }

    std::vector<std::string> unused;

    std::vector<std::string> names;

    for (const auto& attachment : dropped) {
        names.push_back(detail::attachment_name(attachment.id, attachment.hash));

        if (attachment.thumbnail_hash) {
            names.push_back(detail::attachment_name(attachment.id, attachment.thumbnail_hash));
        }
    }

    for (auto& name : names) {
        auto statement = database_.prepare("SELECT 1 FROM message_cache WHERE origin = ? AND instr(data, ?) > 0 LIMIT 1");

        if (!statement) {
            return failed(statement);
        }

        for (auto bound : { statement->bind(1, origin), statement->bind(2, name) }) {
            if (!bound) {
                return std::unexpected { std::move(bound.error()) };
            }
        }

        auto used = statement->step();

        if (!used) {
            return failed(used);
        }

        if (!*used) {
            unused.push_back(std::move(name));
        }
    }

    if (auto committed = transaction->commit(); !committed) {
        return std::unexpected { std::move(committed.error()) };
    }

    return unused;
}

DbResult<std::pair<std::vector<Message>, bool>> Store::cached_messages(std::string_view origin, std::string_view channel_id, int limit)
{
    auto statement = database_.prepare(R"sql(
        SELECT data FROM message_cache WHERE origin = ? AND channel_id = ? ORDER BY cursor DESC LIMIT ?)sql");

    if (!statement) {
        return failed(statement);
    }

    for (auto bound : { statement->bind(1, origin), statement->bind(2, channel_id), statement->bind(3, std::int64_t { limit + 1 }) }) {
        if (!bound) {
            return std::unexpected { std::move(bound.error()) };
        }
    }

    std::vector<Message> messages;

    while (true) {
        auto row = statement->step();

        if (!row) {
            return failed(row);
        }

        if (!*row) {
            break;
        }

        if (auto message = message_from(statement->column_text(0))) {
            messages.push_back(std::move(*message));
        }
    }

    bool more = std::cmp_greater(messages.size(), limit);

    if (more) {
        messages.pop_back();
    }

    std::ranges::reverse(messages);
    return std::pair { std::move(messages), more };
}

} // namespace binguschat::core::storage
