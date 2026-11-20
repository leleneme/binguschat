// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "poll_ranking.hpp"
#include "storage/sqlite.hpp"
#include "storage/store.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <random>
#include <string>

using namespace binguschat::core;
using namespace binguschat::core::detail;
using namespace std::chrono_literals;

namespace {

namespace fs = std::filesystem;

constexpr WallTime NOW { 1'800'000'000'000ms };

// How large a 24-hour-half-life activity count must be to stand for this many events per hour.
double activity_for(double per_hour)
{
    return per_hour * 24 / std::numbers::ln2;
}

PollStats quiet_stats()
{
    PollStats stats;
    stats.activity = { .value = 0, .updated_at = NOW };
    stats.relevance = { .value = 0, .updated_at = NOW };
    stats.tier = PollTier::COLD;
    return stats;
}

struct TemporaryFile {
    fs::path path = fs::temp_directory_path()
        / std::format("binguschat-poll-{}-{}.sqlite3", std::chrono::steady_clock::now().time_since_epoch().count(), std::random_device { }());

    TemporaryFile() = default;
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    ~TemporaryFile()
    {
        std::error_code ignored;
        fs::remove(path, ignored);
    }
};

storage::GuildRecord guild_record(std::string id)
{
    return storage::GuildRecord {
        .session_id = "gs",
        .token = "guild-token",
        .guild = Guild {
            .id = std::move(id),
            .origin = "https://guild.example",
            .member_id = "m1",
            .idle_expires_at = NOW,
            .identity_revalidate_at = NOW,
            .identity_hard_expires_at = NOW,
            .revalidation_due = false,
        },
    };
}

} // namespace

TEST_CASE("decayed counts halve every half-life and add new events")
{
    DecayedCount count { .value = 8, .updated_at = NOW };

    CHECK(decayed(count, NOW + 24h, ACTIVITY_HALF_LIFE) == doctest::Approx(4));
    CHECK(decayed(count, NOW + 72h, ACTIVITY_HALF_LIFE) == doctest::Approx(1));

    // A clock that went back never makes a count grow.
    CHECK(decayed(count, NOW - 24h, ACTIVITY_HALF_LIFE) == doctest::Approx(8));

    observe(count, 3, NOW + 24h, ACTIVITY_HALF_LIFE);
    CHECK(count.value == doctest::Approx(7));
    CHECK(count.updated_at == NOW + 24h);

    // The rate a steady stream settles at is the stream's own rate.
    DecayedCount steady { };

    for (int hour = 0; hour < 24 * 30; ++hour) {
        observe(steady, 10, NOW + std::chrono::hours { hour }, ACTIVITY_HALF_LIFE);
    }

    CHECK(rate(steady, NOW + std::chrono::hours { 24 * 30 - 1 }, ACTIVITY_HALF_LIFE, 1h) == doctest::Approx(10).epsilon(0.05));
}

TEST_CASE("tiers follow the first matching row of the ranking table")
{
    SUBCASE("something concerning, or a view, in the last day is warm")
    {
        PollStats stats = quiet_stats();
        stats.last_concerning = NOW - 23h;
        CHECK(target_tier(stats, NOW) == PollTier::WARM);

        stats.last_concerning = NOW - 25h;
        stats.last_viewed = NOW - 1h;
        CHECK(target_tier(stats, NOW) == PollTier::WARM);
    }

    SUBCASE("a view in the last week, steady relevance or a busy guild is normal")
    {
        PollStats stats = quiet_stats();
        stats.last_viewed = NOW - std::chrono::days { 6 };
        CHECK(target_tier(stats, NOW) == PollTier::NORMAL);

        stats = quiet_stats();
        stats.relevance.value = 3 / std::numbers::ln2 * 1.01;
        CHECK(target_tier(stats, NOW) == PollTier::NORMAL);

        stats = quiet_stats();
        stats.activity.value = activity_for(21);
        CHECK(target_tier(stats, NOW) == PollTier::NORMAL);
    }

    SUBCASE("some activity is quiet, none is cold")
    {
        PollStats stats = quiet_stats();
        stats.activity.value = activity_for(2);
        CHECK(target_tier(stats, NOW) == PollTier::QUIET);

        // The same count a few days later has decayed below one an hour.
        CHECK(target_tier(stats, NOW + std::chrono::days { 2 }) == PollTier::COLD);

        stats.last_viewed = NOW - std::chrono::days { 8 };
        stats.activity.value = 0;
        CHECK(target_tier(stats, NOW) == PollTier::COLD);
    }
}

TEST_CASE("guilds heat up at once and cool down one tier at a time")
{
    CHECK(next_tier(PollTier::COLD, PollTier::COLD, true) == PollTier::WARM);
    CHECK(next_tier(PollTier::COLD, PollTier::NORMAL, false) == PollTier::NORMAL);
    CHECK(next_tier(PollTier::WARM, PollTier::COLD, false) == PollTier::NORMAL);
    CHECK(next_tier(PollTier::NORMAL, PollTier::COLD, false) == PollTier::QUIET);
    CHECK(next_tier(PollTier::QUIET, PollTier::QUIET, false) == PollTier::QUIET);

    CHECK(poll_pause(PollTier::WARM) == 5s);
    CHECK(poll_pause(PollTier::COLD) == 60min);
    CHECK(long_poll_wait(PollTier::WARM) == 25s);
    CHECK(long_poll_wait(PollTier::NORMAL) == 0s);

    for (PollTier tier : { PollTier::WARM, PollTier::NORMAL, PollTier::QUIET, PollTier::COLD }) {
        CHECK(poll_tier_from(to_string(tier)) == tier);
    }

    CHECK_FALSE(poll_tier_from("lukewarm"));
}

TEST_CASE("polling statistics are stored with the guild and survive session updates")
{
    TemporaryFile file;

    PollStats stats {
        .state_cursor = "10",
        .poll_cursor = "42",
        .activity = { .value = 12.5, .updated_at = NOW },
        .relevance = { .value = 1.25, .updated_at = NOW - 1h },
        .last_viewed = NOW - 2h,
        .last_concerning = std::nullopt,
        .tier = PollTier::QUIET,
    };

    {
        auto store = storage::Store::open(file.path);
        REQUIRE(store);

        // A new guild is saved with its statistics.
        storage::GuildRecord record = guild_record("g1");
        record.poll.tier = PollTier::WARM;
        REQUIRE(store->save_guild(record));
        REQUIRE(store->save_poll_stats(record.guild.origin, stats));

        // Saving the session again (a renewal) keeps them.
        record.token = "renewed";
        REQUIRE(store->save_guild(record));
    }

    auto store = storage::Store::open(file.path);
    REQUIRE(store);
    auto loaded = store->load();
    REQUIRE(loaded);
    REQUIRE(loaded->guilds.size() == 1);

    const PollStats& restored = loaded->guilds[0].poll;
    CHECK(loaded->guilds[0].token == "renewed");
    CHECK(restored.state_cursor == "10");
    CHECK(restored.poll_cursor == "42");
    CHECK(restored.activity.value == doctest::Approx(12.5));
    CHECK(restored.activity.updated_at == NOW);
    CHECK(restored.relevance.updated_at == NOW - 1h);
    CHECK(restored.last_viewed == NOW - 2h);
    CHECK_FALSE(restored.last_concerning);
    CHECK(restored.tier == PollTier::QUIET);

    // Another guild at the same origin starts over.
    REQUIRE(store->save_guild(guild_record("g2")));
    loaded = store->load();
    REQUIRE(loaded);
    CHECK_FALSE(loaded->guilds[0].poll.poll_cursor);
    CHECK(loaded->guilds[0].poll.tier == PollTier::WARM);
}

TEST_CASE("guilds stored before polling existed start warm without cursors")
{
    TemporaryFile file;

    {
        auto database = storage::Database::open(file.path);
        REQUIRE(database);
        REQUIRE(database->execute(R"sql(
            CREATE TABLE settings (key TEXT PRIMARY KEY, value TEXT NOT NULL) STRICT;
            CREATE TABLE id_session (
                singleton INTEGER PRIMARY KEY CHECK (singleton = 1), issuer TEXT NOT NULL, account_id TEXT NOT NULL,
                username TEXT NOT NULL, display_name TEXT NOT NULL, email_verified INTEGER NOT NULL,
                session_id TEXT NOT NULL, token TEXT NOT NULL, expires_at INTEGER NOT NULL) STRICT;
            CREATE TABLE guilds (
                origin TEXT PRIMARY KEY, guild_id TEXT NOT NULL, member_id TEXT NOT NULL, session_id TEXT NOT NULL,
                token TEXT NOT NULL, idle_expires_at INTEGER NOT NULL, identity_revalidate_at INTEGER NOT NULL,
                identity_hard_expires_at INTEGER NOT NULL, revalidation_due INTEGER NOT NULL) STRICT;
            INSERT INTO guilds VALUES ('https://guild.example', 'g1', 'm1', 'gs', 't', 1, 2, 3, 0);
            PRAGMA user_version = 1;
        )sql"));
    }

    auto store = storage::Store::open(file.path);
    REQUIRE(store);
    auto loaded = store->load();
    REQUIRE(loaded);
    REQUIRE(loaded->guilds.size() == 1);

    const PollStats& stats = loaded->guilds[0].poll;
    CHECK_FALSE(stats.state_cursor);
    CHECK_FALSE(stats.poll_cursor);
    CHECK(stats.activity.value == 0);
    CHECK_FALSE(stats.last_viewed);
    CHECK(stats.tier == PollTier::WARM);
}

TEST_CASE("the message cache keeps the newest revision and the newest messages per channel")
{
    auto store = storage::Store::open_in_memory();
    REQUIRE(store);

    auto message = [](int cursor, int revision, std::string content) {
        return Message { .id = std::format("60000000-0000-4000-8000-{:012}", cursor), .channel_id = "c1", .author_member_id = "a",
            .client_message_id = "x", .content = std::move(content), .revision = revision, .cursor = std::to_string(cursor),
            .created_at = NOW, .edited_at = std::nullopt, .deleted = false, .attachments = { }, .mentions = { } };
    };

    std::vector<Message> many;

    for (int cursor = 1; cursor <= storage::Store::MAX_CACHED_PER_CHANNEL + 20; ++cursor) {
        many.push_back(message(cursor, 1, "first"));
    }

    REQUIRE(store->cache_messages("https://guild.example", many));

    // An older revision never replaces a newer one.
    REQUIRE(store->cache_messages("https://guild.example", { message(520, 3, "third") }));
    REQUIRE(store->cache_messages("https://guild.example", { message(520, 2, "second") }));

    auto all = store->cached_messages("https://guild.example", "c1", 1000);
    REQUIRE(all);
    CHECK(all->first.size() == storage::Store::MAX_CACHED_PER_CHANNEL);
    CHECK_FALSE(all->second);
    CHECK(all->first.front().cursor == "21");
    CHECK(all->first.back().content == "third");

    auto latest = store->cached_messages("https://guild.example", "c1", 10);
    REQUIRE(latest);
    CHECK(latest->first.size() == 10);
    CHECK(latest->first.front().cursor == "511");
    CHECK(latest->second);

    // Losing the guild loses its cache.
    REQUIRE(store->remove_guild("https://guild.example"));
    CHECK(store->cached_messages("https://guild.example", "c1", 10)->first.empty());
}

TEST_CASE("a guild's saved state belongs to that guild and leaves with it")
{
    auto store = storage::Store::open_in_memory();
    REQUIRE(store);
    REQUIRE(store->save_guild(guild_record("g1")));

    GuildState state {
        .origin = "https://guild.example",
        .guild_id = "g1",
        .name = "Guild",
        .membership_mode = "open",
        .owner_member_id = std::nullopt,
        .self = Member { .id = "m1", .issuer = "i", .subject = "s", .username = "astra", .display_name = std::nullopt, .bio = std::nullopt,
            .avatar = std::nullopt, .profile_version = 1, .joined_at = NOW, .is_owner = true, .role_ids = { "r1" } },
        .permissions = { },
        .top_role_position = 0,
        .channels = { },
        .roles = { },
        .members = { },
        .members_complete = false,
        .cursor = "7",
        .cached = false,
    };

    REQUIRE(store->save_guild_state(state));

    auto loaded = store->load();
    REQUIRE(loaded);
    REQUIRE(loaded->guilds[0].state);
    CHECK(loaded->guilds[0].state->cached);
    CHECK(loaded->guilds[0].state->cursor == "7");
    CHECK(loaded->guilds[0].state->self.joined_at == NOW);
    CHECK(loaded->guilds[0].state->self.role_ids == std::vector<std::string> { "r1" });
    CHECK_FALSE(loaded->guilds[0].state->members_complete);

    // A state for a guild not stored is not kept.
    state.guild_id = "g2";
    REQUIRE(store->save_guild_state(state));
    CHECK(store->load()->guilds[0].state->guild_id == "g1");

    // Nor does another guild at the same origin inherit it.
    REQUIRE(store->save_guild(guild_record("g2")));
    CHECK_FALSE(store->load()->guilds[0].state);

    REQUIRE(store->save_guild_state(state));
    REQUIRE(store->remove_guild("https://guild.example"));
    REQUIRE(store->save_guild(guild_record("g2")));
    CHECK_FALSE(store->load()->guilds[0].state);
}
