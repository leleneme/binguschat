// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "test_server.hpp"

#include "binguschat/core/core.hpp"
#include "net/json.hpp"
#include "net/protocol.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

using namespace binguschat::core;
using namespace std::chrono_literals;
using binguschat::test::FakeServer;

namespace {

constexpr std::string_view ERROR_BODY = R"({{"error":{{"code":"{}","message":"{}","details":[]}}}})";

// What the fake servers saw, for checking the client's side of the protocol.
struct Seen {
    std::mutex mutex;
    std::vector<std::string> admission_guilds;
    std::vector<std::string> challenge_origins;
    std::vector<std::optional<std::string>> invites;
};

// An ID server accepting astra / "correct horse". Its /me names `issuer`, or itself by default.
std::unique_ptr<FakeServer> id_server(std::shared_ptr<Seen> seen, std::optional<std::string> issuer = std::nullopt)
{
    return std::make_unique<FakeServer>([seen, issuer](httplib::Server& server, const std::string& origin) {
        server.Post("/api/v1/auth/login", [](const httplib::Request& request, httplib::Response& response) {
            auto body = net::parse_json<net::id_api::LoginBody>(request.body);

            if (!body || body->login != "astra" || body->password != "correct horse") {
                response.status = 401;
                response.set_content(std::format(ERROR_BODY, "invalid_credentials", "Invalid credentials"), "application/json");
                return;
            }

            response.set_content(R"({"session_id":"s1","token":"id-token","expires_at":"2026-12-18T00:00:00+00:00"})",
                "application/json");
        });

        server.Get("/api/v1/me", [origin, issuer](const httplib::Request& request, httplib::Response& response) {
            if (request.get_header_value("Authorization") != "Bearer id-token") {
                response.status = 401;
                return;
            }

            response.set_content(std::format(R"({{"id":"u1","issuer":"{}","username":"astra","display_name":"Astra",)"
                                             R"("bio":"","avatar":null,"profile_version":1,"email":"a@example.com",)"
                                             R"("email_verified":true,"activation_pending":false,"session_id":"s1",)"
                                             R"("expires_at":"2026-12-18T00:00:00+00:00"}})",
                                     issuer.value_or(origin)),
                "application/json");
        });

        server.Post("/api/v1/auth/guild-admission", [seen](const httplib::Request& request, httplib::Response& response) {
            auto body = net::parse_json<net::id_api::AdmissionBody>(request.body);

            if (request.get_header_value("Authorization") != "Bearer id-token" || !body) {
                response.status = 401;
                return;
            }

            {
                std::scoped_lock lock { seen->mutex };
                seen->admission_guilds.push_back(body->guild);
            }

            response.set_content(std::format(R"({{"proof":"proof-for {} {}"}})", body->guild, body->challenge), "application/json");
        });
    });
}

// A guild whose discovery document names `names`, or itself by default. It only accepts proofs
// made for itself, with its own challenge.
std::unique_ptr<FakeServer> guild_server(std::shared_ptr<Seen> seen, std::optional<std::string> names = std::nullopt)
{
    return std::make_unique<FakeServer>([seen, names](httplib::Server& server, const std::string& origin) {
        server.Get("/.well-known/binguschat-guild", [origin, names](const httplib::Request&, httplib::Response& response) {
            response.set_content(std::format(R"({{"origin":"{}","guild_id":"g1","protocol_version":1,)"
                                             R"("membership":"open","identity_freshness_days":30,"identity_grace_days":7}})",
                                     names.value_or(origin)),
                "application/json");
        });

        server.Post("/api/v1/auth/challenges", [seen, origin](const httplib::Request&, httplib::Response& response) {
            {
                std::scoped_lock lock { seen->mutex };
                seen->challenge_origins.push_back(origin);
            }

            response.set_content(R"({"challenge":"c1","expires_at":"2026-11-18T12:05:00Z"})", "application/json");
        });

        server.Post("/api/v1/auth/sessions", [seen, origin](const httplib::Request& request, httplib::Response& response) {
            auto body = net::parse_json<net::guild_api::CreateSessionBody>(request.body);

            if (!body || body->proof != std::format("proof-for {} c1", origin)) {
                response.status = 401;
                response.set_content(std::format(ERROR_BODY, "invalid_proof", "Invalid proof"), "application/json");
                return;
            }

            {
                std::scoped_lock lock { seen->mutex };
                seen->invites.push_back(body->invite);
            }

            response.status = 201;
            response.set_content(R"({"token":"guild-token","session_id":"gs1","member_id":"m1",)"
                                 R"("idle_expires_at":"2026-12-18T00:00:00Z","identity_revalidate_at":"2026-12-18T00:00:00Z",)"
                                 R"("identity_hard_expires_at":"2026-12-25T00:00:00Z","revalidation_due":false})",
                "application/json");
        });
    });
}

// A core plus a blocking way to read its events in order.
class Client {
public:
    explicit Client(bool allow_loopback_http = true, std::optional<std::filesystem::path> database = std::nullopt)
        : core_ { Config { .inbox_capacity = 64,
                      .outbox_capacity = 64,
                      .allow_loopback_http = allow_loopback_http,
                      .database_path = std::move(database) },
            [this] {
                std::scoped_lock lock { mutex_ };
                woken_ = true;
                changed_.notify_one();
            } }
    {
        restored = expect<Restored>();
    }

    // The startup event, always the first one.
    Restored restored;

    RequestId submit(auto command)
    {
        // Answers carry the request they answer; new commands get a fresh ID.
        if (command.request.value == 0) {
            command.request = core_.next_request_id();
        }

        RequestId request = command.request;
        REQUIRE(core_.submit(std::move(command)));
        return request;
    }

    template <typename T>
    T expect()
    {
        auto deadline = Clock::now() + 5s;

        while (pending_.empty()) {
            std::unique_lock lock { mutex_ };
            REQUIRE(changed_.wait_until(lock, deadline, [this] { return woken_; }));
            woken_ = false;
            lock.unlock();

            for (auto& event : core_.drain()) {
                pending_.push_back(std::move(event));
            }
        }

        Event event = std::move(pending_.front());
        pending_.pop_front();

        REQUIRE(std::holds_alternative<T>(event));
        return std::get<T>(std::move(event));
    }

    void sign_in(const std::string& issuer)
    {
        submit(SignIn { .request = { }, .issuer = issuer, .login = "astra", .password = "correct horse" });
        static_cast<void>(expect<SignedIn>());
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool woken_ = false;
    std::deque<Event> pending_;

    // Last: its threads stop before the members its wake callback uses.
    Core core_;
};

} // namespace

TEST_CASE("sign-in logs in and reports the account")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    Client client;

    auto request = client.submit(SignIn { .request = { }, .issuer = id->origin() + "/", .login = "astra", .password = "correct horse" });
    auto signed_in = client.expect<SignedIn>();

    CHECK(signed_in.request == request);
    CHECK(signed_in.account.issuer == id->origin());
    CHECK(signed_in.account.username == "astra");
    CHECK(signed_in.account.email_verified);
    CHECK(signed_in.session_expires_at > WallTime { });
}

TEST_CASE("sign-in reports the server's error code for bad credentials")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    Client client;

    client.submit(SignIn { .request = { }, .issuer = id->origin(), .login = "astra", .password = "wrong" });
    auto failed = client.expect<SignInFailed>();

    CHECK(failed.failure.kind == FailureKind::SERVER);
    CHECK(failed.failure.code == "invalid_credentials");
}

TEST_CASE("sign-in refuses an ID server whose issuer is a different origin")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen, "https://id.example");
    Client client;

    client.submit(SignIn { .request = { }, .issuer = id->origin(), .login = "astra", .password = "correct horse" });
    auto failed = client.expect<SignInFailed>();

    CHECK(failed.failure.kind == FailureKind::PROTOCOL);
    CHECK(failed.failure.code == "issuer_mismatch");
}

TEST_CASE("sign-in rejects invalid and insecure origins without contacting anything")
{
    Client client;

    client.submit(SignIn { .request = { }, .issuer = "not a host!", .login = "a", .password = "b" });
    CHECK(client.expect<SignInFailed>().failure.kind == FailureKind::INVALID_INPUT);

    Client strict { false };

    strict.submit(SignIn { .request = { }, .issuer = "http://127.0.0.1:1", .login = "a", .password = "b" });
    CHECK(strict.expect<SignInFailed>().failure.kind == FailureKind::INVALID_INPUT);
}

TEST_CASE("joining a guild needs an ID session")
{
    Client client;

    client.submit(JoinGuild { .request = { }, .origin = "https://guild.example", .invite = std::nullopt });
    CHECK(client.expect<GuildJoinFailed>().failure.kind == FailureKind::NOT_SIGNED_IN);
}

TEST_CASE("joining a guild gets a proof for its canonical origin and a guild session")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    Client client;
    client.sign_in(id->origin());

    client.submit(JoinGuild { .request = { }, .origin = guild->origin(), .invite = "invite-1" });
    auto joined = client.expect<GuildJoined>();

    CHECK(joined.guild.origin == guild->origin());
    CHECK(joined.guild.id == "g1");
    CHECK(joined.guild.member_id == "m1");
    CHECK(joined.guild.identity_hard_expires_at > joined.guild.identity_revalidate_at);

    std::scoped_lock lock { seen->mutex };
    CHECK(seen->admission_guilds == std::vector { guild->origin() });
    REQUIRE(seen->invites.size() == 1);
    CHECK(seen->invites[0] == "invite-1");
}

TEST_CASE("a confirmed origin change moves every later step to the new origin")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto target = guild_server(seen);
    auto old = guild_server(seen, target->origin());
    Client client;
    client.sign_in(id->origin());

    auto request = client.submit(JoinGuild { .request = { }, .origin = old->origin(), .invite = std::nullopt });
    auto prompt = client.expect<ConfirmOriginChange>();

    CHECK(prompt.request == request);
    CHECK(prompt.from == old->origin());
    CHECK(prompt.to == target->origin());

    client.submit(AnswerOriginChange { .request = request, .accept = true });
    auto joined = client.expect<GuildJoined>();

    CHECK(joined.guild.origin == target->origin());

    std::scoped_lock lock { seen->mutex };
    CHECK(seen->challenge_origins == std::vector { target->origin() });
    CHECK(seen->admission_guilds == std::vector { target->origin() });
}

TEST_CASE("a declined origin change stops before any challenge")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto target = guild_server(seen);
    auto old = guild_server(seen, target->origin());
    Client client;
    client.sign_in(id->origin());

    auto request = client.submit(JoinGuild { .request = { }, .origin = old->origin(), .invite = std::nullopt });
    static_cast<void>(client.expect<ConfirmOriginChange>());

    client.submit(AnswerOriginChange { .request = request, .accept = false });
    CHECK(client.expect<GuildJoinFailed>().failure.kind == FailureKind::DECLINED);

    std::scoped_lock lock { seen->mutex };
    CHECK(seen->challenge_origins.empty());
    CHECK(seen->admission_guilds.empty());
}

TEST_CASE("an origin change that points on again is refused")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto third = guild_server(seen);
    auto second = guild_server(seen, third->origin());
    auto first = guild_server(seen, second->origin());
    Client client;
    client.sign_in(id->origin());

    auto request = client.submit(JoinGuild { .request = { }, .origin = first->origin(), .invite = std::nullopt });
    static_cast<void>(client.expect<ConfirmOriginChange>());

    client.submit(AnswerOriginChange { .request = request, .accept = true });
    auto failed = client.expect<GuildJoinFailed>();

    CHECK(failed.failure.kind == FailureKind::PROTOCOL);
    CHECK(failed.failure.code == "discovery_chain");

    std::scoped_lock lock { seen->mutex };
    CHECK(seen->challenge_origins.empty());
}

TEST_CASE("an unreachable guild fails the join with a network error")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    Client client;
    client.sign_in(id->origin());

    client.submit(JoinGuild { .request = { }, .origin = "http://127.0.0.1:1", .invite = std::nullopt });
    CHECK(client.expect<GuildJoinFailed>().failure.kind == FailureKind::NETWORK);
}

namespace {

// A database file in a fresh temporary directory, removed afterwards.
struct TemporaryDatabase {
    std::filesystem::path directory = std::filesystem::temp_directory_path()
        / std::format("binguschat-test-{}", std::chrono::steady_clock::now().time_since_epoch().count());

    TemporaryDatabase(const TemporaryDatabase&) = delete;
    TemporaryDatabase& operator=(const TemporaryDatabase&) = delete;
    TemporaryDatabase() = default;

    ~TemporaryDatabase()
    {
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }

    [[nodiscard]] std::filesystem::path path() const
    {
        return directory / "data" / "binguschat.sqlite3";
    }
};

} // namespace

TEST_CASE("a restarted core restores the account, guilds and settings, without secrets")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    TemporaryDatabase database;

    {
        Client client { true, database.path() };
        CHECK_FALSE(client.restored.account);

        client.sign_in(id->origin());
        client.submit(JoinGuild { .request = { }, .origin = guild->origin(), .invite = std::nullopt });
        static_cast<void>(client.expect<GuildJoined>());
        client.submit(SetSetting { .request = { }, .setting = { "theme", "dark" } });
    }

    Client restarted { true, database.path() };

    REQUIRE(restarted.restored.account);
    CHECK(restarted.restored.account->username == "astra");
    REQUIRE(restarted.restored.guilds.size() == 1);
    CHECK(restarted.restored.guilds[0].origin == guild->origin());
    CHECK(restarted.restored.guilds[0].member_id == "m1");
    REQUIRE(restarted.restored.settings.size() == 1);
    CHECK(restarted.restored.settings[0].value == "dark");

    // The restored ID session works without signing in again.
    restarted.submit(JoinGuild { .request = { }, .origin = guild->origin(), .invite = std::nullopt });
    CHECK(restarted.expect<GuildJoined>().guild.origin == guild->origin());
}

TEST_CASE("an unopenable database falls back to memory and says so")
{
    TemporaryDatabase database;
    std::filesystem::create_directories(database.path());

    // A directory where the file should be cannot be opened as a database.
    Client client { true, database.path() };

    CHECK_FALSE(client.restored.account);
    CHECK_FALSE(client.expect<StorageFailed>().message.empty());
}
