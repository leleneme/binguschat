// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "binguschat/core/paths.hpp"
#include "cache.hpp"
#include "outbox.hpp"
#include "storage/schema.hpp"
#include "storage/storage.hpp"
#include "storage/store.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <random>
#include <string>

using namespace binguschat::core;
using namespace binguschat::core::storage;
using namespace std::chrono_literals;

namespace {

namespace fs = std::filesystem;

struct TemporaryDirectory {
    fs::path path = fs::temp_directory_path()
        / std::format("binguschat-store-{}-{}", std::chrono::steady_clock::now().time_since_epoch().count(), std::random_device { }());

    TemporaryDirectory() = default;
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

    ~TemporaryDirectory()
    {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

IdSessionRecord session_for(std::string account_id)
{
    return IdSessionRecord {
        .session_id = "s-" + account_id,
        .token = "token-" + account_id,
        .expires_at = WallTime { 1'800'000'000'123ms },
        .account = Account {
            .id = std::move(account_id),
            .issuer = "https://id.example",
            .username = "lena",
            .display_name = "Lena",
            .email_verified = true,
        },
    };
}

GuildRecord guild_at(std::string origin)
{
    return GuildRecord {
        .session_id = "gs",
        .token = "guild-token",
        .guild = Guild {
            .id = "g1",
            .origin = std::move(origin),
            .member_id = "m1",
            .idle_expires_at = WallTime { 1'800'000'000'000ms },
            .identity_revalidate_at = WallTime { 1'800'000'001'000ms },
            .identity_hard_expires_at = WallTime { 1'800'000'002'000ms },
            .revalidation_due = true,
        },
    };
}

void touch(const fs::path& path)
{
    fs::create_directories(path.parent_path());
    std::ofstream { path } << "picture";
}

Message message_with(std::string id, int revision, std::vector<std::string> attachments)
{
    Message message;
    message.id = std::move(id);
    message.channel_id = "c1";
    message.revision = revision;
    message.cursor = "10";

    for (auto& attachment : attachments) {
        message.attachments.emplace_back().id = std::move(attachment);
    }

    return message;
}

EnvironmentLookup environment(std::map<std::string, std::string> variables)
{
    return [variables = std::move(variables)](std::string_view name) -> std::optional<std::string> {
        auto found = variables.find(std::string { name });
        return found == variables.end() ? std::nullopt : std::optional { found->second };
    };
}

} // namespace

TEST_CASE("the store saves and loads sessions, guilds and settings")
{
    auto store = Store::open_in_memory();
    REQUIRE(store);

    REQUIRE(store->save_id_session(session_for("u1")));
    REQUIRE(store->save_guild(guild_at("https://guild.example")));
    REQUIRE(store->save_setting("theme", "light"));
    REQUIRE(store->save_setting("theme", "dark"));

    auto state = store->load();
    REQUIRE(state);
    REQUIRE(state->id_session);
    CHECK(state->id_session->token == "token-u1");
    CHECK(state->id_session->expires_at == WallTime { 1'800'000'000'123ms });
    CHECK(state->id_session->account.email_verified);

    REQUIRE(state->guilds.size() == 1);
    CHECK(state->guilds[0].token == "guild-token");
    CHECK(state->guilds[0].guild.identity_hard_expires_at == WallTime { 1'800'000'002'000ms });
    CHECK(state->guilds[0].guild.revalidation_due);

    REQUIRE(state->settings.size() == 1);
    CHECK(state->settings[0].value == "dark");
}

TEST_CASE("signing in as another account drops the previous account's guild sessions")
{
    auto store = Store::open_in_memory();
    REQUIRE(store);

    REQUIRE(store->save_id_session(session_for("u1")));
    REQUIRE(store->save_guild(guild_at("https://guild.example")));

    // The same account again keeps them.
    REQUIRE(store->save_id_session(session_for("u1")));
    CHECK(store->load()->guilds.size() == 1);

    REQUIRE(store->save_id_session(session_for("u2")));
    CHECK(store->load()->guilds.empty());
}

TEST_CASE("a database file persists, is owner-only and refuses newer schemas")
{
    TemporaryDirectory directory;
    fs::path path = directory.path / "nested" / "binguschat.sqlite3";

    {
        auto store = Store::open(path);
        REQUIRE(store);
        REQUIRE(store->save_setting("a", "b"));
    }

    auto reopened = Store::open(path);
    REQUIRE(reopened);
    CHECK(reopened->load()->settings.size() == 1);

#if !defined(_WIN32)
    CHECK(fs::status(path).permissions() == (fs::perms::owner_read | fs::perms::owner_write));
    CHECK(fs::status(path.parent_path()).permissions() == fs::perms::owner_all);
#endif

    {
        auto database = Database::open(path);
        REQUIRE(database);
        REQUIRE(database->execute(std::format("PRAGMA user_version = {}", schema_version() + 1)));
    }

    CHECK_FALSE(Store::open(path));
}

TEST_CASE("XDG directories come from absolute XDG variables, else from HOME")
{
    auto defaults = xdg_user_directories(environment({ { "HOME", "/home/lena" } }));
    REQUIRE(defaults);
    CHECK(defaults->config == fs::path { "/home/lena/.config/binguschat" });
    CHECK(defaults->data == fs::path { "/home/lena/.local/share/binguschat" });
    CHECK(defaults->cache == fs::path { "/home/lena/.cache/binguschat" });
    CHECK(database_path(*defaults) == fs::path { "/home/lena/.local/share/binguschat/binguschat.sqlite3" });

    auto custom = xdg_user_directories(environment({
        { "HOME", "/home/lena" },
        { "XDG_CONFIG_HOME", "/cfg" },
        { "XDG_DATA_HOME", "/data" },
        { "XDG_CACHE_HOME", "relative/cache" },
    }));
    REQUIRE(custom);
    CHECK(custom->config == fs::path { "/cfg/binguschat" });
    CHECK(custom->data == fs::path { "/data/binguschat" });

    // Relative values are ignored, as the XDG specification requires.
    CHECK(custom->cache == fs::path { "/home/lena/.cache/binguschat" });

    // HOME must be absolute, and is needed only when a variable is missing.
    CHECK_FALSE(xdg_user_directories(environment({ })));
    CHECK_FALSE(xdg_user_directories(environment({ { "HOME", "relative" } })));
    CHECK(xdg_user_directories(environment({ { "XDG_CONFIG_HOME", "/c" }, { "XDG_DATA_HOME", "/d" }, { "XDG_CACHE_HOME", "/e" } })));
}

TEST_CASE("a data folder holds the database, with configuration and cache inside it")
{
    auto directories = directories_in("/tmp/other-client/");
    CHECK(directories.data == fs::path { "/tmp/other-client/" });
    CHECK(directories.config == fs::path { "/tmp/other-client/config" });
    CHECK(directories.cache == fs::path { "/tmp/other-client/cache" });
    CHECK(database_path(directories) == fs::path { "/tmp/other-client/binguschat.sqlite3" });

    auto relative = directories_in("profiles/../emily");
    CHECK(relative.data == fs::current_path() / "emily");
}

TEST_CASE("a tombstone removes the cached files of its attachments")
{
    TemporaryDirectory cache;
    std::string origin = "https://guild.example";
    auto store = Store::open_in_memory();
    REQUIRE(store);

    Storage storage { std::move(*store), std::make_shared<detail::Outbox>(8, nullptr), cache.path };

    touch(detail::attachment_path(cache.path, origin, "a1"));
    touch(detail::attachment_path(cache.path, origin, "a2"));
    touch(detail::attachment_path(cache.path, origin, "other"));

    storage.handle(CacheMessages { origin, { message_with("m1", 1, { "a1", "a2" }) } });
    CHECK(fs::exists(detail::attachment_path(cache.path, origin, "a1")));

    Message tombstone = message_with("m1", 2, { });
    tombstone.deleted = true;
    storage.handle(CacheMessages { origin, { tombstone } });

    CHECK_FALSE(fs::exists(detail::attachment_path(cache.path, origin, "a1")));
    CHECK_FALSE(fs::exists(detail::attachment_path(cache.path, origin, "a2")));
    CHECK(fs::exists(detail::attachment_path(cache.path, origin, "other")));
}

TEST_CASE("forgetting a guild removes its downloaded attachments only")
{
    TemporaryDirectory cache;
    auto store = Store::open_in_memory();
    REQUIRE(store);

    Storage storage { std::move(*store), std::make_shared<detail::Outbox>(8, nullptr), cache.path };

    touch(detail::attachment_path(cache.path, "https://one.example", "a1"));
    touch(detail::attachment_path(cache.path, "https://two.example", "a1"));

    storage.handle(RemoveGuild { "https://one.example" });

    CHECK_FALSE(fs::exists(detail::attachment_folder(cache.path, "https://one.example")));
    CHECK(fs::exists(detail::attachment_path(cache.path, "https://two.example", "a1")));
}

TEST_CASE("the cache sweep removes old files, then the least recently used over the limit")
{
    TemporaryDirectory cache;
    auto now = fs::file_time_type::clock::now();
    constexpr std::uintmax_t MEBIBYTE = 1024 * 1024;

    auto make = [&](const fs::path& path, std::uintmax_t size, std::chrono::hours age) {
        touch(path);
        fs::resize_file(path, size);
        fs::last_write_time(path, now - age);
    };

    fs::path stale = cache.path / "attachments" / "guild" / "stale";
    fs::path part = cache.path / "attachments" / "guild" / "big.part";
    fs::path avatar = cache.path / "avatars" / "id" / "mine.webp";

    make(stale, 10, 40 * 24h);
    make(part, 10, 40 * 24h);
    make(avatar, 10, 40 * 24h);
    make(cache.path / "attachments" / "guild" / "oldest", 59 * MEBIBYTE, 3 * 24h);
    make(cache.path / "attachments" / "guild" / "middle", 59 * MEBIBYTE, 2 * 24h);
    make(cache.path / "avatars" / "id" / "newest", 59 * MEBIBYTE, 1h);

    auto swept = detail::sweep_cache(cache.path, avatar, now);

    CHECK(swept.files == 2);
    CHECK_FALSE(fs::exists(stale));
    CHECK_FALSE(fs::exists(cache.path / "attachments" / "guild" / "oldest"));
    CHECK(fs::exists(cache.path / "attachments" / "guild" / "middle"));
    CHECK(fs::exists(cache.path / "avatars" / "id" / "newest"));
    CHECK(fs::exists(part));
    CHECK(fs::exists(avatar));

    // Serving a file refreshes it, so it outlives an older one next time.
    detail::touch_cached_file(cache.path / "attachments" / "guild" / "middle");
    CHECK(fs::last_write_time(cache.path / "attachments" / "guild" / "middle") > now - 1h);
}

TEST_CASE("startup clean-up removes unfinished downloads and old pasted pictures")
{
    TemporaryDirectory cache;
    auto now = fs::file_time_type::clock::now();

    auto make = [&](const fs::path& path, std::chrono::minutes age) {
        touch(path);
        fs::last_write_time(path, now - age);
    };

    make(cache.path / "attachments" / "guild" / "crashed.part", 300min);
    make(cache.path / "avatars" / "id" / "crashed.part", 300min);
    make(cache.path / "attachments" / "guild" / "running.part", 1min);
    make(cache.path / "attachments" / "guild" / "done", 300min);
    make(cache.path / "pasted" / "image-old.png", 8 * 24h);
    make(cache.path / "pasted" / "image-new.png", 24h);

    auto removed = detail::clean_cache_leftovers(cache.path, now);

    CHECK(removed.files == 3);
    CHECK_FALSE(fs::exists(cache.path / "attachments" / "guild" / "crashed.part"));
    CHECK_FALSE(fs::exists(cache.path / "avatars" / "id" / "crashed.part"));
    CHECK_FALSE(fs::exists(cache.path / "pasted" / "image-old.png"));
    CHECK(fs::exists(cache.path / "attachments" / "guild" / "running.part"));
    CHECK(fs::exists(cache.path / "attachments" / "guild" / "done"));
    CHECK(fs::exists(cache.path / "pasted" / "image-new.png"));
}
