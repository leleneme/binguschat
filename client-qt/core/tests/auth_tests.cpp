// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "test_server.hpp"

#include "binguschat/core/core.hpp"
#include "coordinator.hpp"
#include "net/json.hpp"
#include "net/protocol.hpp"
#include "net/timestamp.hpp"
#include "storage/store.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <condition_variable>
#include <atomic>
#include <deque>
#include <functional>
#include <fstream>
#include <map>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <ranges>
#include <utility>
#include <string>
#include <thread>
#include <vector>

using namespace binguschat::core;
using namespace std::chrono_literals;
using binguschat::test::FakeServer;

namespace {

constexpr std::string_view ERROR_BODY = R"({{"error":{{"code":"{}","message":"{}","details":[]}}}})";

void fail(httplib::Response& response, int status, std::string_view code)
{
    response.status = status;
    response.set_content(std::format(ERROR_BODY, code, code), "application/json");
}

// What the fake servers saw, for checking the client's side of the protocol.
struct Seen {
    std::mutex mutex;
    std::vector<std::string> admission_guilds;
    std::vector<std::string> challenge_origins;
    std::vector<std::optional<std::string>> invites;
    std::vector<std::string> renew_bearers;
    std::atomic<int> me_calls = 0;

    // The account as the fake ID server holds it, and what the client ended there: "logout",
    // "logout-all", "password", "deleted", and on the guild "guild <session> <bearer>".
    struct FakeProfile {
        std::string display_name = "Lena";
        std::string bio;
        std::optional<std::string> avatar;
        std::int64_t version = 1;
    };

    FakeProfile profile;
    std::vector<std::string> ended;
    std::atomic<int> avatar_downloads = 0;

    // Public profile lookups, and how many carried credentials.
    std::atomic<int> profile_lookups = 0;
    std::atomic<int> profile_credentials = 0;

    [[nodiscard]] std::vector<std::string> ends()
    {
        std::scoped_lock lock { mutex };
        return ended;
    }

    // Behavior switches for upkeep tests.
    std::atomic<bool> reject_me = false;
    std::atomic<bool> revoke_sessions = false;
    std::atomic<int> busy_renewals = 0;
    std::atomic<int> busy_retry_after = 0;
    std::atomic<bool> revalidation_due_header = false;
    std::atomic<bool> require_revalidation = false;
    std::atomic<bool> short_freshness = false;
    std::atomic<int> snapshot_calls = 0;
    std::atomic<bool> snapshot_names_other_origin = false;
    std::atomic<bool> snapshot_down = false;
    std::atomic<bool> replace_token = false;

    // The guild's record of the user: by default another identity, so profiles are never compared.
    // Once a test names the ID server here, it is the signed-in account, holding the profile version
    // of its last revalidation (unless the guild keeps the old profile).
    std::string self_issuer;
    std::int64_t guild_profile_version = 1;
    std::atomic<bool> guild_keeps_profile = false;

    // Background polls: queued answers (served in order, then an empty answer at the same cursor),
    // the query of every poll ("after=…&wait=…", after "-" when absent), and how many polls to
    // refuse with resync_required first.
    std::deque<std::string> poll_answers;
    std::vector<std::string> poll_queries;
    std::atomic<int> resync_polls = 0;

    [[nodiscard]] std::vector<std::string> polls()
    {
        std::scoped_lock lock { mutex };
        return poll_queries;
    }

    // The event socket: frames to send after ready on the next connection, a close code to end it
    // with right after, upgrades to refuse (with the 409 resync_required answer), the query of
    // every upgrade ("after=…", "-" when absent), and how many connections ended.
    std::deque<std::string> ws_frames;
    std::atomic<int> ws_close_code = 0;
    std::atomic<int> ws_refusals = 0;
    std::vector<std::string> ws_queries;
    std::atomic<int> ws_ended = 0;

    [[nodiscard]] std::vector<std::string> sockets()
    {
        std::scoped_lock lock { mutex };
        return ws_queries;
    }

    // Messages: the guild's store, answers to force on the next sends (503, 429 or 403), the client
    // message ID of every send in arrival order, and a switch that stores the next message, tells
    // the socket, and then answers 503 as if the answer were lost.
    struct FakeMessage {
        std::string id;
        std::string channel_id;
        std::string author;
        std::string client_message_id;
        std::optional<std::string> content;
        int revision = 1;
        int cursor = 0;
        bool deleted = false;

        // Attachment IDs and file names.
        std::vector<std::pair<std::string, std::string>> attachments = { };
    };

    std::vector<FakeMessage> messages;

    // Attachments: uploaded files by ID, how many uploads to refuse with 429, counts,
    // a switch that refuses the next send with attachments as if its uploads had expired, and one
    // that makes history unavailable.
    struct FakeFile {
        std::string filename;
        std::string bytes;
    };

    std::map<std::string, FakeFile> files;
    std::atomic<int> upload_rate_limits = 0;
    std::atomic<int> uploads = 0;
    std::atomic<int> downloads = 0;
    std::atomic<bool> reject_attachments_once = false;
    std::atomic<bool> history_down = false;
    int next_cursor = 1000;
    int next_event = 10;
    std::deque<int> send_failures;
    std::vector<std::string> sends;
    std::atomic<bool> lose_send_answer = false;

    [[nodiscard]] std::vector<std::string> sent()
    {
        std::scoped_lock lock { mutex };
        return sends;
    }

    // Waits up to five seconds for the condition.
    static bool await(const std::function<bool()>& condition)
    {
        auto deadline = std::chrono::steady_clock::now() + 5s;

        while (!condition()) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }

            std::this_thread::sleep_for(10ms);
        }

        return true;
    }

    // Waits up to five seconds for at least `count` polls.
    std::vector<std::string> await_polls(std::size_t count)
    {
        auto deadline = std::chrono::steady_clock::now() + 5s;

        while (polls().size() < count && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(10ms);
        }

        return polls();
    }
};

constexpr std::string_view CHANNEL = "20000000-0000-4000-8000-000000000002";
constexpr std::string_view OTHER_AUTHOR = "50000000-0000-4000-8000-000000000009";
constexpr std::string_view SELF_AUTHOR = "50000000-0000-4000-8000-000000000001";

std::string fake_message_json(const Seen::FakeMessage& message)
{
    std::string attachments;

    for (const auto& [id, filename] : message.attachments) {
        attachments += std::format(R"({}{{"id":"{}","filename":"{}","size":0,"url":"https://guild.invalid/attachments/{}",)"
                                   R"("width":null,"height":null,"content_type":"application/octet-stream"}})",
            attachments.empty() ? "" : ",", id, filename, id);
    }

    return std::format(R"({{"id":"{}","channel_id":"{}","author_member_id":"{}","client_message_id":"{}","content":{},"revision":{},)"
                       R"("cursor":"{}","created_at":"2026-11-18T00:00:00Z","edited_at":null,"deleted":{},"attachments":[{}],"mentions":[]}})",
        message.id, message.channel_id, message.author, message.client_message_id,
        message.content ? std::format("\"{}\"", *message.content) : "null", message.revision, message.cursor,
        message.deleted ? "true" : "false", attachments);
}

std::string uuid_for(std::string_view prefix, int index)
{
    return std::format("{}-0000-4000-8000-{:012}", prefix, index);
}

// Adds `count` messages by someone else to the fake guild's channel, with cursors 1, 2, ...
void seed_messages(Seen& seen, int count)
{
    std::scoped_lock lock { seen.mutex };

    for (int index = 1; index <= count; ++index) {
        seen.messages.push_back(Seen::FakeMessage { .id = uuid_for("60000000", index), .channel_id = std::string { CHANNEL },
            .author = std::string { OTHER_AUTHOR }, .client_message_id = uuid_for("70000000", index),
            .content = std::format("message {}", index), .revision = 1, .cursor = index, .deleted = false });
    }
}

constexpr std::string_view POLL_BODY = R"({{"v":1,"cursor":"{}","more":{},"retention_seconds":86400,"relevant":[{}],)"
                                       R"("activity":{{"events":{},"channels":[{}]}}}})";

constexpr int FAKE_MEMBER_COUNT = 250;

constexpr std::string_view PERMISSIONS_ALL = R"({"manage_guild":true,"manage_roles":true,"manage_emojis":true,"manage_invites":true,"kick_members":true,)"
                                             R"("ban_members":true,"manage_channels":true,"view_channel":true,"read_history":true,)"
                                             R"("send_messages":true,"manage_messages":true,"connect":true,"speak":true,"video":true,"stream":true,)"
                                             R"("moderate_voice":true})";

std::string fake_member_id(int index)
{
    return std::format("00000000-0000-4000-8000-{:012}", index);
}

std::string fake_member(int index)
{
    return std::format(R"({{"id":"{}","issuer":"https://id.example","subject":"10000000-0000-4000-8000-{:012}",)"
                       R"("username":"user{}","display_name":null,"bio":null,"avatar":null,"profile_version":1,)"
                       R"("joined_at":"2026-11-01T00:00:00Z","is_owner":{},"role_ids":[]}})",
        fake_member_id(index), index, index, index == 0 ? "true" : "false");
}

std::string fake_self(Seen& seen)
{
    std::scoped_lock lock { seen.mutex };

    if (seen.self_issuer.empty()) {
        return fake_member(0);
    }

    return std::format(R"({{"id":"{}","issuer":"{}","subject":"u1","username":"lena","display_name":null,"bio":null,)"
                       R"("avatar":null,"profile_version":{},"joined_at":"2026-11-01T00:00:00Z","is_owner":true,"role_ids":[]}})",
        fake_member_id(0), seen.self_issuer, seen.guild_profile_version);
}

constexpr std::string_view SESSION_BODY = R"({{"token":{},"session_id":"gs1","member_id":"m1","idle_expires_at":"{}",)"
                                          R"("identity_revalidate_at":"{}","identity_hard_expires_at":"{}","revalidation_due":false}})";

// An ID server accepting lena / "correct horse". Its /me names `issuer`, or itself by default.
std::unique_ptr<FakeServer> id_server(std::shared_ptr<Seen> seen, std::optional<std::string> issuer = std::nullopt)
{
    return std::make_unique<FakeServer>([seen, issuer](httplib::Server& server, const std::string& origin) {
        server.Post("/api/v1/auth/login", [](const httplib::Request& request, httplib::Response& response) {
            auto body = net::parse_json<net::id_api::LoginBody>(request.body);

            if (!body || body->login != "lena" || body->password != "correct horse") {
                fail(response, 401, "invalid_credentials");
                return;
            }

            response.set_content(R"({"session_id":"s1","token":"id-token","expires_at":"2026-12-18T00:00:00+00:00"})",
                "application/json");
        });

        server.Get("/api/v1/me", [seen, origin, issuer](const httplib::Request& request, httplib::Response& response) {
            ++seen->me_calls;

            if (request.get_header_value("Authorization") != "Bearer id-token" || seen->reject_me) {
                fail(response, 401, "invalid_session");
                return;
            }

            std::scoped_lock lock { seen->mutex };
            const auto& profile = seen->profile;

            response.set_content(std::format(R"({{"id":"u1","issuer":"{}","username":"lena","display_name":"{}",)"
                                             R"("bio":"{}","avatar":{},"profile_version":{},"email":"a@example.com",)"
                                             R"("email_verified":true,"activation_pending":false,"session_id":"s1",)"
                                             R"("expires_at":"2026-12-18T00:00:00+00:00"}})",
                                     issuer.value_or(origin), profile.display_name, profile.bio,
                                     profile.avatar ? std::format(R"("{}")", *profile.avatar) : "null", profile.version),
                "application/json");
        });

        // Account settings. Each needs the session; the password ones need "correct horse".
        auto authorized = [](const httplib::Request& request, httplib::Response& response) {
            if (request.get_header_value("Authorization") == "Bearer id-token") {
                return true;
            }

            fail(response, 401, "invalid_session");
            return false;
        };

        auto password_ok = [](const std::string& body, std::string_view member, httplib::Response& response) {
            if (body.contains(std::format(R"("{}":"correct horse")", member))) {
                return true;
            }

            fail(response, 400, "invalid_credentials");
            return false;
        };

        auto profile_body = [seen] {
            const auto& profile = seen->profile;
            return std::format(R"({{"username":"lena","display_name":"{}","bio":"{}","avatar":{},"profile_version":{}}})", profile.display_name,
                profile.bio, profile.avatar ? std::format(R"("{}")", *profile.avatar) : "null", profile.version);
        };

        server.Post("/api/v1/auth/logout", [seen, authorized](const httplib::Request& request, httplib::Response& response) {
            if (authorized(request, response)) {
                std::scoped_lock lock { seen->mutex };
                seen->ended.push_back("logout");
                response.status = 204;
            }
        });

        server.Post("/api/v1/auth/logout-all", [seen, authorized, password_ok](const httplib::Request& request, httplib::Response& response) {
            if (authorized(request, response) && password_ok(request.body, "password", response)) {
                std::scoped_lock lock { seen->mutex };
                seen->ended.push_back("logout-all");
                response.status = 204;
            }
        });

        server.Patch("/api/v1/me", [seen, authorized, profile_body](const httplib::Request& request, httplib::Response& response) {
            auto body = net::parse_json<net::id_api::ProfileBody>(request.body);

            if (!authorized(request, response) || !body) {
                return;
            }

            std::scoped_lock lock { seen->mutex };
            seen->profile.display_name = body->display_name.value_or(seen->profile.display_name);
            seen->profile.bio = body->bio.value_or(seen->profile.bio);
            ++seen->profile.version;
            response.set_content(profile_body(), "application/json");
        });

        server.Put("/api/v1/me/avatar", [seen, origin, authorized](const httplib::Request& request, httplib::Response& response) {
            if (!authorized(request, response)) {
                return;
            }

            if (request.get_header_value("Content-Type") != "image/png" || request.body != "png bytes") {
                fail(response, 415, "unsupported_image");
                return;
            }

            std::scoped_lock lock { seen->mutex };
            seen->profile.avatar = origin + "/avatars/0a1b2c.webp";
            ++seen->profile.version;
            response.set_content(std::format(R"({{"avatar":"{}","profile_version":{}}})", *seen->profile.avatar, seen->profile.version),
                "application/json");
        });

        server.Delete("/api/v1/me/avatar", [seen, authorized, profile_body](const httplib::Request& request, httplib::Response& response) {
            if (authorized(request, response)) {
                std::scoped_lock lock { seen->mutex };
                seen->profile.avatar.reset();
                ++seen->profile.version;
                response.set_content(profile_body(), "application/json");
            }
        });

        // Public profiles: the last digits of the ID pick what the server answers.
        server.Get(R"(/api/v1/users/([0-9a-f-]+))", [seen, origin](const httplib::Request& request, httplib::Response& response) {
            ++seen->profile_lookups;

            if (request.has_header("Authorization") || request.has_header("Cookie")) {
                ++seen->profile_credentials;
            }

            std::string id = request.matches[1];

            if (id.ends_with("3")) {
                fail(response, 404, "user_not_found");
                return;
            }

            std::string answered = id.ends_with("2") ? "10000000-0000-4000-8000-000000000009" : id;
            std::string avatar = id.ends_with("4") ? "https://elsewhere.example/avatars/0a1b2c.webp" : origin + "/avatars/0a1b2c.webp";

            response.set_content(std::format(R"({{"id":"{}","issuer":"{}","username":"joao","display_name":"João","bio":"Hello",)"
                                             R"("avatar":"{}","profile_version":3}})",
                                     answered, origin, avatar),
                "application/json");
        });

        server.Get("/avatars/0a1b2c.webp", [seen](const httplib::Request&, httplib::Response& response) {
            ++seen->avatar_downloads;
            response.set_content("RIFF webp bytes", "image/webp");
        });

        server.Post("/api/v1/me/password", [seen, authorized, password_ok](const httplib::Request& request, httplib::Response& response) {
            if (authorized(request, response) && password_ok(request.body, "current_password", response)) {
                std::scoped_lock lock { seen->mutex };
                seen->ended.push_back("password");
                response.set_content(R"({"recovery_code":"NEW-RECOVERY-CODE"})", "application/json");
            }
        });

        server.Delete("/api/v1/me", [seen, authorized, password_ok](const httplib::Request& request, httplib::Response& response) {
            if (authorized(request, response) && password_ok(request.body, "password", response)) {
                std::scoped_lock lock { seen->mutex };
                seen->ended.push_back("deleted");
                response.status = 204;
            }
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
                fail(response, 401, "invalid_proof");
                return;
            }

            {
                std::scoped_lock lock { seen->mutex };
                seen->invites.push_back(body->invite);
            }

            response.status = 201;
            response.set_content(std::format(SESSION_BODY, R"("guild-token")", "2026-12-18T00:00:00Z", "2026-12-18T00:00:00Z",
                                     "2026-12-25T00:00:00Z"),
                "application/json");
        });

        server.Get("/api/v1/snapshot", [seen, origin](const httplib::Request& request, httplib::Response& response) {
            ++seen->snapshot_calls;

            if (seen->snapshot_down) {
                fail(response, 503, "service_busy");
                return;
            }

            if (request.get_header_value("Authorization") != "Bearer guild-token"
                && request.get_header_value("Authorization") != "Bearer guild-token-2") {
                response.status = 401;
                return;
            }

            std::string named = seen->snapshot_names_other_origin ? "https://elsewhere.example" : origin;
            response.set_content(
                std::format(R"({{"cursor":"{}","guild":{{"guild_id":"g1","origin":"{}","name":"Fake guild",)"
                            R"("membership_mode":"invite_only","owner_member_id":"{}"}},)"
                            R"("self":{{"member":{},"permissions":{},"top_role_position":1}},)"
                            R"("channels":[)"
                            R"({{"id":"20000000-0000-4000-8000-000000000002","name":"random","type":"text","topic":null,"position":2,)"
                            R"("slowmode_seconds":0,"permissions":{{"view_channel":true,"read_history":true,"send_messages":true,"manage_messages":false,)"
                            R"("connect":true,"speak":true,"video":false,"stream":false}},"overrides":null}},)"
                            R"({{"id":"20000000-0000-4000-8000-000000000001","name":"general","type":"text","topic":"Hi","position":1,)"
                            R"("slowmode_seconds":5,"permissions":{{"view_channel":true,"read_history":true,"send_messages":false,"manage_messages":false,)"
                            R"("connect":true,"speak":true,"video":false,"stream":false}},)"
                            R"("overrides":[{{"role_id":"30000000-0000-4000-8000-000000000001","view_channel":null,"read_history":null,"send_messages":false,"manage_messages":null,)"
                            R"("connect":null,"speak":null,"video":null,"stream":null}}]}}],)"
                            R"("roles":[)"
                            R"({{"id":"30000000-0000-4000-8000-000000000000","name":"@everyone","color":0,"position":0,"is_everyone":true,"permissions":{}}},)"
                            R"({{"id":"30000000-0000-4000-8000-000000000001","name":"Mods","color":255,"position":1,"is_everyone":false,"permissions":{}}}],)"
                            R"("emojis":[]}})",
                    seen->snapshot_calls.load(), named, fake_member_id(0), fake_self(*seen), PERMISSIONS_ALL, PERMISSIONS_ALL,
                    PERMISSIONS_ALL),
                "application/json");
        });

        server.Get("/api/v1/members", [](const httplib::Request& request, httplib::Response& response) {
            int limit = std::stoi(request.get_param_value("limit"));
            int start = 0;

            if (request.has_param("after")) {
                std::string after = request.get_param_value("after");
                start = std::stoi(after.substr(after.size() - 12)) + 1;
            }

            std::string body = "[";

            for (int index = start; index < std::min(start + limit, FAKE_MEMBER_COUNT); ++index) {
                body += (index == start ? "" : ",") + fake_member(index);
            }

            response.set_content(body + "]", "application/json");
        });

        // Accepts the original token and the replacement a revalidation may hand out.
        auto authorized = [seen](const httplib::Request& request, httplib::Response& response) {
            auto bearer = request.get_header_value("Authorization");

            if (seen->revoke_sessions || (bearer != "Bearer guild-token" && bearer != "Bearer guild-token-2")) {
                fail(response, 401, "invalid_session");
                return false;
            }

            return true;
        };

        server.Delete(R"(/api/v1/auth/sessions/([a-z0-9]+))", [seen](const httplib::Request& request, httplib::Response& response) {
            std::scoped_lock lock { seen->mutex };
            seen->ended.push_back(std::format("guild {} {}", std::string { request.matches[1] }, request.get_header_value("Authorization")));
            response.status = 204;
        });

        server.Post("/api/v1/auth/sessions/renew", [seen, authorized](const httplib::Request& request, httplib::Response& response) {
            {
                std::scoped_lock lock { seen->mutex };
                seen->renew_bearers.push_back(request.get_header_value("Authorization"));
            }

            if (seen->revalidation_due_header) {
                response.set_header("Binguschat-Revalidation-Due", "true");
            }

            if (seen->require_revalidation) {
                fail(response, 401, "identity_revalidation_required");
                return;
            }

            if (seen->busy_renewals > 0) {
                --seen->busy_renewals;

                if (seen->busy_retry_after > 0) {
                    response.set_header("Retry-After", std::to_string(seen->busy_retry_after.load()));
                }

                fail(response, 503, "service_busy");
                return;
            }

            if (authorized(request, response)) {
                response.set_content(std::format(SESSION_BODY, "null", "2026-12-20T00:00:00Z", "2026-12-18T00:00:00Z",
                                         "2026-12-25T00:00:00Z"),
                    "application/json");
            }
        });

        server.Post("/api/v1/auth/sessions/revalidate", [seen, origin, authorized](const httplib::Request& request, httplib::Response& response) {
            auto body = net::parse_json<net::guild_api::ProofBody>(request.body);

            if (!authorized(request, response)) {
                return;
            }

            if (!body || body->proof != std::format("proof-for {} c1", origin)) {
                fail(response, 400, "invalid_proof");
                return;
            }

            seen->require_revalidation = false;
            seen->revalidation_due_header = false;

            if (!seen->guild_keeps_profile) {
                std::scoped_lock lock { seen->mutex };
                seen->guild_profile_version = seen->profile.version;
            }

            // A short freshness window puts the next deadline less than ten days out.
            std::string_view fresh_until = seen->short_freshness ? "2026-12-12T00:00:00Z" : "2027-01-17T00:00:00Z";

            response.set_content(std::format(SESSION_BODY, seen->replace_token ? R"("guild-token-2")" : "null",
                                     "2027-01-17T00:00:00Z", fresh_until, "2027-01-24T00:00:00Z"),
                "application/json");
        });

        // The upgrade is checked before it happens, as the guild does.
        server.set_pre_routing_handler([seen, authorized](const httplib::Request& request, httplib::Response& response) {
            if (request.path != "/api/v1/events") {
                return httplib::Server::HandlerResponse::Unhandled;
            }

            if (!authorized(request, response)) {
                return httplib::Server::HandlerResponse::Handled;
            }

            if (seen->ws_refusals > 0) {
                --seen->ws_refusals;

                {
                    std::scoped_lock lock { seen->mutex };
                    seen->ws_queries.push_back("after=" + (request.has_param("after") ? request.get_param_value("after") : "-"));
                }

                fail(response, 409, "resync_required");
                return httplib::Server::HandlerResponse::Handled;
            }

            return httplib::Server::HandlerResponse::Unhandled;
        });

        server.WebSocket("/api/v1/events", [seen](const httplib::Request& request, httplib::ws::WebSocket& socket) {
            std::string after = request.has_param("after") ? request.get_param_value("after") : "-";
            std::deque<std::string> frames;

            {
                std::scoped_lock lock { seen->mutex };
                seen->ws_queries.push_back("after=" + after);
                frames = std::move(seen->ws_frames);
                seen->ws_frames.clear();
            }

            socket.send(std::format(R"({{"v":1,"op":"ready","cursor":"{}","resumed":{},"member_id":"m1","session_id":"gs1"}})",
                after == "-" ? "0" : after, after == "-" ? "false" : "true"));

            for (const auto& frame : frames) {
                socket.send(frame);
            }

            if (int code = seen->ws_close_code.exchange(0); code != 0) {
                socket.close(static_cast<httplib::ws::CloseStatus>(code), "closing");
                ++seen->ws_ended;
                return;
            }

            // Until the client goes away.
            socket.set_read_timeout(100ms);
            std::string message;

            while (socket.read(message) != httplib::ws::ReadResult::Fail) {
                std::deque<std::string> more;

                {
                    std::scoped_lock lock { seen->mutex };
                    more = std::move(seen->ws_frames);
                    seen->ws_frames.clear();
                }

                for (const auto& frame : more) {
                    socket.send(frame);
                }
            }

            ++seen->ws_ended;
        });

        server.Get(R"(/api/v1/channels/([0-9a-f-]+)/messages)", [seen, authorized](const httplib::Request& request, httplib::Response& response) {
            if (!authorized(request, response)) {
                return;
            }

            if (seen->history_down) {
                fail(response, 503, "service_busy");
                return;
            }

            std::string channel = request.matches[1];
            int limit = std::stoi(request.get_param_value("limit"));
            std::optional<int> before;

            if (request.has_param("before")) {
                before = std::stoi(request.get_param_value("before"));
            }

            std::vector<Seen::FakeMessage> page;

            {
                std::scoped_lock lock { seen->mutex };

                for (const auto& message : seen->messages | std::views::reverse) {
                    if (message.channel_id == channel && (!before || message.cursor < *before) && std::cmp_less(page.size(), limit)) {
                        page.push_back(message);
                    }
                }
            }

            std::string body = "[";

            for (const auto& message : page) {
                body += (body.size() > 1 ? "," : "") + fake_message_json(message);
            }

            response.set_content(body + "]", "application/json");
        });

        server.Post(R"(/api/v1/channels/([0-9a-f-]+)/messages)", [seen, authorized](const httplib::Request& request, httplib::Response& response) {
            if (!authorized(request, response)) {
                return;
            }

            auto body = net::parse_json<net::guild_api::SendMessageBody>(request.body);

            if (!body) {
                response.status = 400;
                return;
            }

            std::scoped_lock lock { seen->mutex };
            seen->sends.push_back(body->client_message_id);

            if (!seen->send_failures.empty()) {
                int status = seen->send_failures.front();
                seen->send_failures.pop_front();

                if (status == 429) {
                    response.set_header("Retry-After", "3");
                }

                fail(response, status, status == 429 ? "slowmode" : status == 403 ? "missing_permission" : "service_busy");
                return;
            }

            bool expired = !body->attachment_ids.empty() && seen->reject_attachments_once.exchange(false);
            bool unknown = std::ranges::any_of(body->attachment_ids, [&](const auto& id) { return !seen->files.contains(id); });

            if (expired || unknown) {
                fail(response, 400, "invalid_attachments");
                return;
            }

            auto existing = std::ranges::find(seen->messages, body->client_message_id, &Seen::FakeMessage::client_message_id);

            if (existing != seen->messages.end()) {
                response.set_content(fake_message_json(*existing), "application/json");
                return;
            }

            Seen::FakeMessage message { .id = uuid_for("80000000", seen->next_cursor), .channel_id = request.matches[1],
                .author = std::string { SELF_AUTHOR }, .client_message_id = body->client_message_id, .content = body->content,
                .revision = 1, .cursor = seen->next_cursor++, .deleted = false };

            for (const auto& id : body->attachment_ids) {
                message.attachments.emplace_back(id, seen->files.at(id).filename);
            }

            seen->messages.push_back(message);

            if (seen->lose_send_answer.exchange(false)) {
                seen->ws_frames.push_back(std::format(R"({{"v":1,"op":"event","cursor":"{}","type":"message.created","channel_id":"{}",)"
                                                      R"("resource_id":"{}","revision":1,"data":{}}})",
                    seen->next_event++, message.channel_id, message.id, fake_message_json(message)));
                fail(response, 503, "service_busy");
                return;
            }

            response.status = 201;
            response.set_content(fake_message_json(message), "application/json");
        });

        server.Post("/api/v1/attachments", [seen, authorized](const httplib::Request& request, httplib::Response& response) {
            if (!authorized(request, response)) {
                return;
            }

            ++seen->uploads;
            std::scoped_lock lock { seen->mutex };

            if (seen->upload_rate_limits > 0) {
                --seen->upload_rate_limits;
                response.set_header("Retry-After", "2");
                fail(response, 429, "upload_rate_limited");
                return;
            }

            std::string id = uuid_for("90000000", static_cast<int>(seen->files.size()) + 1);
            std::string filename = request.get_param_value("filename");
            seen->files[id] = Seen::FakeFile { filename, request.body };

            response.status = 201;
            response.set_content(std::format(R"({{"id":"{}","filename":"{}","size":{},"url":"https://guild.invalid/attachments/{}",)"
                                             R"("width":null,"height":null,"content_type":"application/octet-stream"}})",
                                     id, filename, request.body.size(), id),
                "application/json");
        });

        server.Get(R"(/attachments/([0-9a-f-]+))", [seen, authorized](const httplib::Request& request, httplib::Response& response) {
            if (!authorized(request, response)) {
                return;
            }

            ++seen->downloads;
            std::scoped_lock lock { seen->mutex };
            auto found = seen->files.find(request.matches[1]);

            if (found == seen->files.end()) {
                fail(response, 404, "attachment_not_found");
                return;
            }

            response.set_content(found->second.bytes, "application/octet-stream");
        });

        server.Get("/api/v1/events/poll", [seen, authorized](const httplib::Request& request, httplib::Response& response) {
            if (!authorized(request, response)) {
                return;
            }

            std::string after = request.has_param("after") ? request.get_param_value("after") : "-";
            std::string answer;

            {
                std::scoped_lock lock { seen->mutex };
                seen->poll_queries.push_back(std::format("after={}&wait={}", after, request.get_param_value("wait")));

                if (!seen->poll_answers.empty()) {
                    answer = std::move(seen->poll_answers.front());
                    seen->poll_answers.pop_front();
                }
            }

            if (seen->resync_polls > 0) {
                --seen->resync_polls;
                fail(response, 409, "resync_required");
                return;
            }

            // Without a cursor, the head is about where the latest snapshot was.
            if (answer.empty()) {
                answer = std::format(POLL_BODY, after == "-" ? std::to_string(seen->snapshot_calls.load()) : after, "false", "", 0, "");
            }

            response.set_content(answer, "application/json");
        });
    });
}

// The fake servers' sessions are dated from this time.
constexpr std::string_view JOINED_AT = "2026-11-18T00:00:00Z";

// A settable wall clock for the core's session deadlines. Changing it wakes the client using it, so
// the core notices the new time at once.
class FakeClock {
public:
    explicit FakeClock(std::string_view start)
        : now_ { net::parse_timestamp(start).value().time_since_epoch().count() }
    {
    }

    void set(std::string_view time)
    {
        now_ = net::parse_timestamp(time).value().time_since_epoch().count();
        changed();
    }

    void advance(std::chrono::milliseconds by)
    {
        now_ += by.count();
        changed();
    }

    std::function<void()> on_change;

    [[nodiscard]] WallTime now() const
    {
        return WallTime { std::chrono::milliseconds { now_.load() } };
    }

    [[nodiscard]] std::function<WallTime()> function()
    {
        return [this] { return WallTime { std::chrono::milliseconds { now_.load() } }; };
    }

private:
    void changed() const
    {
        if (on_change) {
            on_change();
        }
    }

    std::atomic<std::int64_t> now_;
};

// Moves the fake clock on by `step` every 10 ms (a second at a time is about 100 seconds per real
// second) until `done`. Unlike setting it, this cannot outrun a client that has not acted on an
// answer yet: whatever it schedules is reached a moment later.
bool advance_until(FakeClock& clock, const std::function<bool()>& done, std::chrono::milliseconds step = 1s)
{
    return Seen::await([&] {
        if (done()) {
            return true;
        }

        clock.advance(step);
        return false;
    });
}

struct ClientOptions {
    bool allow_loopback_http = true;
    std::optional<std::filesystem::path> database;
    FakeClock* clock = nullptr;
    std::optional<std::filesystem::path> cache = std::nullopt;
    bool debug = false;
};

// A core plus a blocking way to read its events in order.
class Client {
public:
    explicit Client(ClientOptions options = { })
        : clock_ { options.clock }
        , core_ { Config { .inbox_capacity = 64,
                      .outbox_capacity = 64,
                      .allow_loopback_http = options.allow_loopback_http,
                      .database_path = std::move(options.database),
                      .cache_directory = std::move(options.cache),
                      .wall_clock = options.clock != nullptr ? options.clock->function() : nullptr,
                      .debug_capture = options.debug },
            [this] {
                std::scoped_lock lock { mutex_ };
                woken_ = true;
                changed_.notify_one();
            } }
    {
        if (clock_ != nullptr) {
            clock_->on_change = [this] { static_cast<void>(core_.submit(Ping { core_.next_request_id(), { } })); };
        }

        restored = expect<Restored>();
    }

    ~Client()
    {
        if (clock_ != nullptr) {
            clock_->on_change = nullptr;
        }
    }

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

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
        Event event = next();
        REQUIRE(std::holds_alternative<T>(event));
        return std::get<T>(std::move(event));
    }

    Event next()
    {
        auto deadline = Clock::now() + 5s;

        while (pending_.empty()) {
            pump(deadline);
        }

        Event event = std::move(pending_.front());
        pending_.pop_front();
        return event;
    }

    // Every connection published for the guild so far, oldest first. Connection changes are kept
    // here instead of among the other events, which they would interleave anywhere.
    [[nodiscard]] std::vector<GuildConnection> connections(const std::string& origin)
    {
        std::vector<GuildConnection> found;

        for (const auto& change : connections_) {
            if (change.origin == origin) {
                found.push_back(change.connection);
            }
        }

        return found;
    }

    // Waits until the guild's latest connection is `wanted`; other events wait for next().
    void await_connection(const std::string& origin, GuildConnection wanted)
    {
        auto deadline = Clock::now() + 5s;

        while (connections(origin).empty() || connections(origin).back() != wanted) {
            pump(deadline);
        }
    }

    // Like expect, but skips events of the Skip types, which background upkeep may interleave.
    template <typename T, typename... Skip>
    T expect_skipping()
    {
        while (true) {
            Event event = next();

            if (std::holds_alternative<T>(event)) {
                return std::get<T>(std::move(event));
            }

            REQUIRE((std::holds_alternative<Skip>(event) || ...));
        }
    }

    // Reads events, whatever comes between, until one of type T that satisfies `accept`.
    template <typename T>
    T until(const std::function<bool(const T&)>& accept = [](const T&) { return true; })
    {
        while (true) {
            Event event = next();

            if (auto* found = std::get_if<T>(&event); found != nullptr && accept(*found)) {
                return std::move(*found);
            }
        }
    }

    [[nodiscard]] Core& core()
    {
        return core_;
    }

    void pump(Clock::time_point deadline)
    {
        std::unique_lock lock { mutex_ };
        REQUIRE(changed_.wait_until(lock, deadline, [this] { return woken_; }));
        woken_ = false;
        lock.unlock();

        take_ready();
    }

    // Takes whatever events are ready, without waiting.
    void take_ready()
    {
        for (auto& event : core_.drain()) {
            if (auto* change = std::get_if<GuildConnectionChanged>(&event)) {
                connections_.push_back(std::move(*change));
            } else if (!std::holds_alternative<Pong>(event)) {
                pending_.push_back(std::move(event));
            }
        }
    }

    GuildJoined join(const std::string& origin)
    {
        submit(JoinGuild { .request = { }, .origin = origin, .invite = std::nullopt });
        return expect<GuildJoined>();
    }

    void sign_in(const std::string& issuer)
    {
        submit(SignIn { .request = { }, .issuer = issuer, .login = "lena", .password = "correct horse" });
        static_cast<void>(expect<SignedIn>());
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool woken_ = false;
    std::deque<Event> pending_;

    std::vector<GuildConnectionChanged> connections_;

    FakeClock* clock_;

    // Last: its threads stop before the members its wake callback uses.
    Core core_;
};

} // namespace

TEST_CASE("sign-in logs in and reports the account, or the server's error code")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    FakeClock clock { JOINED_AT };
    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock } };

    auto request = client.submit(SignIn { .request = { }, .issuer = id->origin() + "/", .login = "lena", .password = "correct horse" });
    auto signed_in = client.expect<SignedIn>();

    CHECK(signed_in.request == request);
    CHECK(signed_in.account.issuer == id->origin());
    CHECK(signed_in.account.username == "lena");
    CHECK(signed_in.account.email_verified);
    CHECK(signed_in.session_expires_at > WallTime { });

    client.submit(SignIn { .request = { }, .issuer = id->origin(), .login = "lena", .password = "wrong" });
    auto failed = client.expect<SignInFailed>();

    CHECK(failed.failure.kind == FailureKind::SERVER);
    CHECK(failed.failure.code == "invalid_credentials");
}

TEST_CASE("sign-in refuses an ID server whose issuer is a different origin")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen, "https://id.example");
    Client client;

    client.submit(SignIn { .request = { }, .issuer = id->origin(), .login = "lena", .password = "correct horse" });
    auto failed = client.expect<SignInFailed>();

    CHECK(failed.failure.kind == FailureKind::PROTOCOL);
    CHECK(failed.failure.code == "issuer_mismatch");
}

TEST_CASE("joining a guild gets a proof for its canonical origin and a guild session")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    FakeClock clock { JOINED_AT };
    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock } };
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
    FakeClock clock { JOINED_AT };
    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock } };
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
    FakeClock clock { JOINED_AT };
    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock } };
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
    FakeClock clock { JOINED_AT };
    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock } };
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

namespace {

// A database file in a fresh temporary directory, removed afterwards.
struct TemporaryDatabase {
    std::filesystem::path directory = std::filesystem::temp_directory_path()
        / std::format("binguschat-test-{}-{}", std::chrono::steady_clock::now().time_since_epoch().count(), std::random_device { }());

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

    [[nodiscard]] ClientOptions options(FakeClock* clock = nullptr) const
    {
        return ClientOptions { .allow_loopback_http = true, .database = path(), .clock = clock };
    }
};

} // namespace

TEST_CASE("a restarted core restores the account, guilds and settings, without secrets")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    TemporaryDatabase database;
    FakeClock clock { JOINED_AT };

    {
        Client client { database.options(&clock) };
        CHECK_FALSE(client.restored.account);

        client.sign_in(id->origin());
        client.join(guild->origin());
        client.submit(SetSetting { .request = { }, .setting = { "theme", "dark" } });
    }

    Client restarted { database.options(&clock) };

    REQUIRE(restarted.restored.account);
    CHECK(restarted.restored.account->username == "lena");
    REQUIRE(restarted.restored.guilds.size() == 1);
    CHECK(restarted.restored.guilds[0].origin == guild->origin());
    CHECK(restarted.restored.guilds[0].member_id == "m1");
    REQUIRE(restarted.restored.settings.size() == 1);
    CHECK(restarted.restored.settings[0].value == "dark");

    // The restored ID session works without signing in again.
    restarted.submit(JoinGuild { .request = { }, .origin = guild->origin(), .invite = std::nullopt });
    CHECK(restarted.expect_skipping<GuildJoined, AccountUpdated, GuildUpdated, GuildStateChanged>().guild.origin == guild->origin());
}

TEST_CASE("an unopenable database falls back to memory and says so")
{
    TemporaryDatabase database;
    std::filesystem::create_directories(database.path());

    // A directory where the file should be cannot be opened as a database.
    Client client { database.options() };

    CHECK_FALSE(client.restored.account);
    CHECK_FALSE(client.expect<StorageFailed>().message.empty());
}

namespace {

WallTime at(std::string_view time)
{
    return net::parse_timestamp(time).value();
}

// Signs in and joins one guild at JOINED_AT on the fake clock.
struct Joined {
    std::shared_ptr<Seen> seen = std::make_shared<Seen>();
    std::unique_ptr<FakeServer> id = id_server(seen);
    std::unique_ptr<FakeServer> guild = guild_server(seen);
    FakeClock clock { JOINED_AT };

    // Downloads go to a temporary directory.
    TemporaryDatabase files;
    Client client;

    Joined()
        : client { ClientOptions {
              .allow_loopback_http = true, .database = std::nullopt, .clock = &clock, .cache = files.directory / "cache" } }
    {
        client.sign_in(id->origin());
        client.join(guild->origin());
        state = client.expect<GuildStateChanged>().state;
    }

    std::shared_ptr<const GuildState> state;
};

} // namespace

TEST_CASE("guild sessions are renewed, and the ID session refreshed, about once a day")
{
    Joined joined;

    joined.clock.set("2026-11-19T01:00:00Z");
    auto updated = joined.client.expect_skipping<GuildUpdated, AccountUpdated>();

    CHECK(updated.guild.idle_expires_at == at("2026-12-20T00:00:00Z"));
    CHECK(Seen::await([&] { return joined.seen->me_calls == 2; }));

    std::scoped_lock lock { joined.seen->mutex };
    CHECK(joined.seen->renew_bearers == std::vector<std::string> { "Bearer guild-token" });
}

TEST_CASE("revalidation starts around day 20 and adopts a replacement token")
{
    Joined joined;
    joined.seen->replace_token = true;

    // Ten days before the freshness deadline, past the twelve hours of jitter.
    joined.clock.set("2026-12-08T13:00:00Z");
    auto revalidated = joined.client.expect_skipping<GuildUpdated, AccountUpdated>();

    CHECK(revalidated.guild.identity_revalidate_at == at("2027-01-17T00:00:00Z"));
    CHECK(revalidated.guild.identity_hard_expires_at == at("2027-01-24T00:00:00Z"));

    {
        std::scoped_lock lock { joined.seen->mutex };
        CHECK(joined.seen->admission_guilds == std::vector { joined.guild->origin(), joined.guild->origin() });
    }

    // The next renewal uses the replacement secret.
    joined.clock.set("2026-12-10T00:00:00Z");
    static_cast<void>(joined.client.expect_skipping<GuildUpdated, AccountUpdated>());

    std::scoped_lock lock { joined.seen->mutex };
    REQUIRE_FALSE(joined.seen->renew_bearers.empty());
    CHECK(joined.seen->renew_bearers.back() == "Bearer guild-token-2");
}

TEST_CASE("a guild session the server revoked is lost")
{
    Joined joined;
    joined.seen->revoke_sessions = true;

    joined.clock.set("2026-11-19T01:00:00Z");
    auto lost = joined.client.expect_skipping<GuildSessionLost, AccountUpdated>();

    CHECK(lost.origin == joined.guild->origin());
    CHECK(lost.reason.code == "invalid_session");
}

TEST_CASE("sessions past their deadlines are dropped without asking the servers")
{
    Joined joined;

    joined.clock.set("2027-02-01T00:00:00Z");

    CHECK(joined.client.expect<SignedOut>().reason.kind == FailureKind::EXPIRED);
    auto lost = joined.client.expect<GuildSessionLost>();
    CHECK(lost.reason.kind == FailureKind::EXPIRED);
    CHECK(lost.reason.code == "session_expired");
}

namespace {

    std::size_t admissions(Seen& seen)
    {
        std::scoped_lock lock { seen.mutex };
        return seen.admission_guilds.size();
    }

    std::size_t renewals(Seen& seen)
    {
        std::scoped_lock lock { seen.mutex };
        return seen.renew_bearers.size();
    }

    // Makes the guild's record of the user the signed-in account, and loads it again.
    void guild_knows_account(Joined& joined)
    {
        {
            std::scoped_lock lock { joined.seen->mutex };
            joined.seen->self_issuer = joined.id->origin();
        }

        joined.client.submit(RefreshGuild { .request = { }, .origin = joined.guild->origin() });
        static_cast<void>(joined.client.until<GuildStateChanged>());
    }

} // namespace

TEST_CASE("a newer profile reaches the guild by revalidating")
{
    Joined joined;
    guild_knows_account(joined);
    CHECK(admissions(*joined.seen) == 1);

    joined.client.submit(UpdateProfile { .request = { }, .display_name = std::nullopt, .bio = "Plays the cello" });
    REQUIRE(Seen::await([&] { return admissions(*joined.seen) == 2; }));
    static_cast<void>(joined.client.until<GuildUpdated>());

    joined.client.submit(RefreshGuild { .request = { }, .origin = joined.guild->origin() });
    CHECK(joined.client.until<GuildStateChanged>().state->self.profile_version == 2);

    // A day later only the renewal runs: the guild has the profile.
    joined.clock.set("2026-11-19T01:00:00Z");
    REQUIRE(advance_until(joined.clock, [&] { return renewals(*joined.seen) == 1; }));
    static_cast<void>(joined.client.until<GuildUpdated>());
    CHECK(admissions(*joined.seen) == 2);
}

TEST_CASE("a guild that keeps an older profile is asked once per profile version")
{
    Joined joined;
    joined.seen->guild_keeps_profile = true;
    guild_knows_account(joined);

    joined.client.submit(UpdateProfile { .request = { }, .display_name = std::nullopt, .bio = "Plays the cello" });
    REQUIRE(Seen::await([&] { return admissions(*joined.seen) == 2; }));
    static_cast<void>(joined.client.until<GuildUpdated>());

    joined.client.submit(RefreshGuild { .request = { }, .origin = joined.guild->origin() });
    CHECK(joined.client.until<GuildStateChanged>().state->self.profile_version == 1);

    joined.clock.set("2026-11-19T01:00:00Z");
    REQUIRE(advance_until(joined.clock, [&] { return renewals(*joined.seen) == 1; }));
    static_cast<void>(joined.client.until<GuildUpdated>());
    CHECK(admissions(*joined.seen) == 2);
}

TEST_CASE("refreshing the account on request picks up changes made elsewhere, at most every five minutes")
{
    Joined joined;
    guild_knows_account(joined);

    // Sign-in just read the account.
    joined.clock.advance(1min);
    joined.client.submit(RefreshAccount { .request = { } });

    {
        std::scoped_lock lock { joined.seen->mutex };
        joined.seen->profile.display_name = "Lena M";
        ++joined.seen->profile.version;
    }

    joined.clock.advance(6min);
    joined.client.submit(RefreshAccount { .request = { } });

    while (joined.client.until<AccountUpdated>().account.display_name != "Lena M") { }

    CHECK(joined.seen->me_calls == 2);
    CHECK(Seen::await([&] { return admissions(*joined.seen) == 2; }));
}

TEST_CASE("a rejected ID session signs out but keeps guild sessions")
{
    Joined joined;
    joined.seen->reject_me = true;

    joined.clock.set("2026-11-19T01:00:00Z");
    auto signed_out = joined.client.expect_skipping<SignedOut, GuildUpdated>();

    CHECK(signed_out.reason.code == "invalid_session");

    // The guild session is still renewed afterwards.
    joined.clock.set("2026-11-20T02:00:00Z");
    static_cast<void>(joined.client.expect_skipping<GuildUpdated>());
}

TEST_CASE("signing out ends every session and forgets the account's data, but not the settings")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    TemporaryDatabase database;
    FakeClock clock { JOINED_AT };

    {
        Client client { database.options(&clock) };
        client.sign_in(id->origin());
        client.join(guild->origin());
        client.submit(SetSetting { .request = { }, .setting = { "theme", "dark" } });
        client.submit(SaveDraft { .request = { }, .draft = { guild->origin(), "c1", "half a thought" } });

        client.submit(SignOut { .request = { } });
        auto signed_out = client.until<SignedOut>();

        CHECK(signed_out.requested);
        CHECK(signed_out.reason.code == "signed_out");

        // Account commands need an account again.
        client.submit(UpdateProfile { .request = { }, .display_name = "Lena", .bio = std::nullopt });
        CHECK(client.until<AccountActionFailed>().failure.kind == FailureKind::NOT_SIGNED_IN);
    }

    // The servers were told, each with its own session, even though the client stopped at once.
    auto ended = seen->ends();
    CHECK(std::ranges::contains(ended, std::string { "logout" }));
    CHECK(std::ranges::contains(ended, std::string { "guild gs1 Bearer guild-token" }));

    Client restarted { database.options(&clock) };

    CHECK_FALSE(restarted.restored.account);
    CHECK(restarted.restored.guilds.empty());
    CHECK(restarted.restored.drafts.empty());
    REQUIRE(restarted.restored.settings.size() == 1);
}

TEST_CASE("an avatar is uploaded, downloaded into the cache, and removed")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    TemporaryDatabase files;
    FakeClock clock { JOINED_AT };
    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock, .cache = files.directory } };
    client.sign_in(id->origin());

    client.submit(SetAvatar { .request = { }, .image = "png bytes", .content_type = "image/png" });

    // First the new URL, then the same account with the file once it is downloaded.
    auto changed = client.until<AccountUpdated>();
    REQUIRE(changed.account.avatar);
    CHECK(changed.account.avatar->ends_with("/avatars/0a1b2c.webp"));
    CHECK_FALSE(changed.account.avatar_file);
    static_cast<void>(client.until<AccountActionDone>());

    auto shown = client.until<AccountUpdated>([](const AccountUpdated& update) { return update.account.avatar_file.has_value(); });
    REQUIRE(shown.account.avatar_file);
    CHECK(shown.account.avatar_file->string().starts_with(files.directory.string()));

    std::ifstream file { *shown.account.avatar_file, std::ios::binary };
    std::string bytes { std::istreambuf_iterator<char> { file }, { } };
    CHECK(bytes == "RIFF webp bytes");

    client.submit(RemoveAvatar { .request = { } });
    auto removed = client.until<AccountUpdated>();
    CHECK_FALSE(removed.account.avatar);
    CHECK_FALSE(removed.account.avatar_file);
    CHECK(seen->avatar_downloads == 1);
}

TEST_CASE("avatar URLs outside the ID server's avatars are not followed")
{
    Account account { .id = "u1", .issuer = "https://id.example", .username = "lena", .display_name = "Lena" };
    std::filesystem::path cache = "/cache";

    account.avatar = "https://id.example/avatars/0a1b2c.webp";
    CHECK(detail::avatar_path(cache, account) == cache / "avatars" / "https___id.example" / "0a1b2c.webp");

    account.avatar = "https://elsewhere.example/avatars/0a1b2c.webp";
    CHECK_FALSE(detail::avatar_path(cache, account));

    account.avatar = "https://id.example/avatars/../secret";
    CHECK_FALSE(detail::avatar_path(cache, account));

    account.avatar = "https://id.example/avatars/a/b.webp";
    CHECK_FALSE(detail::avatar_path(cache, account));
}

namespace {

std::string profile_subject(int last)
{
    return std::format("10000000-0000-4000-8000-{:012}", last);
}

}

TEST_CASE("a profile is fetched from its ID server without credentials, and kept for a minute")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    FakeClock clock { "2026-11-18T00:00:00Z" };
    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock } };

    client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(1) });
    auto fetched = client.until<ProfileFetched>();
    CHECK(fetched.issuer == id->origin());
    CHECK(fetched.subject == profile_subject(1));
    CHECK(fetched.profile.username == "joao");
    CHECK(fetched.profile.display_name == "João");
    CHECK(fetched.profile.bio == "Hello");
    CHECK(fetched.profile.avatar == id->origin() + "/avatars/0a1b2c.webp");
    CHECK(fetched.profile.profile_version == 3);

    client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(1) });
    CHECK(client.until<ProfileFetched>().profile.username == "joao");
    CHECK(seen->profile_lookups == 1);

    clock.advance(61s);
    client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(1) });
    static_cast<void>(client.until<ProfileFetched>());
    CHECK(seen->profile_lookups == 2);
    CHECK(seen->profile_credentials == 0);
}

TEST_CASE("profile requests that overlap share one exchange")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    Client client;

    RequestId first = client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(1) });
    RequestId second = client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(1) });

    CHECK(client.until<ProfileFetched>().request == first);
    CHECK(client.until<ProfileFetched>().request == second);
    CHECK(seen->profile_lookups == 1);
}

TEST_CASE("profile requests with a malformed issuer or subject are refused before anything is sent")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    Client strict { ClientOptions { .allow_loopback_http = false, .database = std::nullopt, .clock = { } } };
    Client client;

    strict.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(1) });
    CHECK(strict.until<ProfileFetchFailed>().failure.kind == FailureKind::INVALID_INPUT);

    client.submit(FetchProfile { .request = { }, .issuer = id->origin() + "/", .subject = profile_subject(1) });
    CHECK(client.until<ProfileFetchFailed>().failure.kind == FailureKind::INVALID_INPUT);

    client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = "u1" });
    CHECK(client.until<ProfileFetchFailed>().failure.kind == FailureKind::INVALID_INPUT);

    client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(1) + "/../me" });
    CHECK(client.until<ProfileFetchFailed>().failure.kind == FailureKind::INVALID_INPUT);

    CHECK(seen->profile_lookups == 0);
}

TEST_CASE("a profile about another account is refused, a foreign avatar dropped, an unknown user reported")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    Client client;

    client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(2) });
    CHECK(client.until<ProfileFetchFailed>().failure.kind == FailureKind::PROTOCOL);

    client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(4) });
    auto fetched = client.until<ProfileFetched>();
    CHECK(fetched.profile.display_name == "João");
    CHECK_FALSE(fetched.profile.avatar);

    client.submit(FetchProfile { .request = { }, .issuer = id->origin(), .subject = profile_subject(3) });
    auto missing = client.until<ProfileFetchFailed>();
    CHECK(missing.failure.kind == FailureKind::SERVER);
    CHECK(missing.failure.code == "user_not_found");
}

TEST_CASE("changing the password gives a new recovery code and signs out, keeping guilds")
{
    Joined joined;

    joined.client.submit(ChangePassword { .request = { }, .current_password = "wrong", .new_password = "new horse battery" });
    CHECK(joined.client.until<AccountActionFailed>().failure.code == "invalid_credentials");

    joined.client.submit(ChangePassword { .request = { }, .current_password = "correct horse", .new_password = "new horse battery" });
    CHECK(joined.client.until<AccountActionDone>().recovery_code == "NEW-RECOVERY-CODE");

    auto signed_out = joined.client.until<SignedOut>();
    CHECK_FALSE(signed_out.requested);
    CHECK(signed_out.reason.code == "password_changed");

    // The guild session still works.
    joined.client.submit(RefreshGuild { .request = { }, .origin = joined.guild->origin() });
    static_cast<void>(joined.client.until<GuildStateChanged>());
}

TEST_CASE("signing out everywhere and deleting the account need the password")
{
    {
        Joined joined;

        joined.client.submit(SignOutEverywhere { .request = { }, .password = "wrong" });
        CHECK(joined.client.until<AccountActionFailed>().failure.code == "invalid_credentials");

        joined.client.submit(SignOutEverywhere { .request = { }, .password = "correct horse" });
        static_cast<void>(joined.client.until<AccountActionDone>());
        CHECK(joined.client.until<SignedOut>().reason.code == "signed_out_everywhere");
    }

    Joined joined;
    joined.client.submit(DeleteAccount { .request = { }, .password = "correct horse" });
    static_cast<void>(joined.client.until<AccountActionDone>());

    auto signed_out = joined.client.until<SignedOut>();
    CHECK(signed_out.requested);
    CHECK(signed_out.reason.code == "account_deleted");
    CHECK(std::ranges::contains(joined.seen->ends(), std::string { "deleted" }));
}

TEST_CASE("a renewal that asks for revalidation turns into one")
{
    Joined joined;

    SUBCASE("a successful renewal with a Binguschat-Revalidation-Due header")
    {
        joined.seen->revalidation_due_header = true;
        joined.clock.set("2026-11-19T01:00:00Z");
        static_cast<void>(joined.client.expect_skipping<GuildUpdated, AccountUpdated>());
    }

    SUBCASE("a renewal refused with identity_revalidation_required")
    {
        joined.seen->require_revalidation = true;
        joined.clock.set("2026-11-19T01:00:00Z");
    }

    auto revalidated = joined.client.expect_skipping<GuildUpdated, AccountUpdated>();
    CHECK(revalidated.guild.identity_revalidate_at == at("2027-01-17T00:00:00Z"));

    std::scoped_lock lock { joined.seen->mutex };
    CHECK(joined.seen->admission_guilds.size() == 2);
}

TEST_CASE("upkeep retries wait at least as long as Retry-After")
{
    Joined joined;
    joined.seen->busy_renewals = 1;
    joined.seen->busy_retry_after = 600;

    joined.clock.set("2026-11-19T01:00:00Z");

    auto renewals = [&] {
        std::scoped_lock lock { joined.seen->mutex };
        return joined.seen->renew_bearers.size();
    };

    // The retry waits the ten minutes the server asked for, not the ordinary one-minute backoff.
    REQUIRE(Seen::await([&] { return renewals() >= 1; }));
    REQUIRE(advance_until(joined.clock, [&] { return renewals() >= 2; }, 10s));
    CHECK(joined.clock.now() >= at("2026-11-19T01:10:00Z"));
    static_cast<void>(joined.client.expect_skipping<GuildUpdated, AccountUpdated, GuildActivity>());
}

TEST_CASE("a revalidation that leaves the next one already due does not repeat at once")
{
    Joined joined;
    joined.seen->short_freshness = true;

    joined.clock.set("2026-12-08T13:00:00Z");
    auto revalidated = joined.client.expect_skipping<GuildUpdated, AccountUpdated>();
    CHECK(revalidated.guild.identity_revalidate_at == at("2026-12-12T00:00:00Z"));

    std::this_thread::sleep_for(1500ms);

    {
        std::scoped_lock lock { joined.seen->mutex };
        CHECK(joined.seen->admission_guilds.size() == 2);
    }

    // A day later it may revalidate again.
    joined.clock.set("2026-12-09T14:00:00Z");
    static_cast<void>(joined.client.expect_skipping<GuildUpdated, AccountUpdated>());

    std::scoped_lock lock { joined.seen->mutex };
    CHECK(joined.seen->admission_guilds.size() >= 3);
}

TEST_CASE("joining a guild loads its state: snapshot, then every member page")
{
    Joined joined;
    const GuildState& state = *joined.state;

    CHECK(state.cursor == "1");
    CHECK(state.self.is_owner);

    // Channels by position; roles from highest to lowest.
    REQUIRE(state.channels.size() == 2);
    CHECK(state.channels[0].name == "general");
    REQUIRE(state.channels[0].overrides.size() == 1);
    CHECK(state.channels[0].overrides[0].send_messages == false);
    CHECK_FALSE(state.channels[0].overrides[0].view_channel);

    REQUIRE(state.roles.size() == 2);
    CHECK(state.roles[0].name == "Mods");

    // 250 members over two pages of 200.
    CHECK(state.members.size() == 250);
    CHECK(state.members_complete);
    CHECK(state.members.back().username == "user249");
}

TEST_CASE("a snapshot describing another guild is rejected")
{
    auto seen = std::make_shared<Seen>();
    seen->snapshot_names_other_origin = true;
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    FakeClock clock { JOINED_AT };
    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock } };
    client.sign_in(id->origin());

    client.join(guild->origin());
    auto failed = client.expect<GuildLoadFailed>();

    CHECK(failed.failure.kind == FailureKind::PROTOCOL);
    CHECK(failed.failure.code == "guild_mismatch");
}

namespace {

constexpr std::string_view MENTION_FRAME = R"({"v":1,"op":"event","cursor":"11","type":"message.created",)"
                                           R"("channel_id":"20000000-0000-4000-8000-000000000002",)"
                                           R"("resource_id":"40000000-0000-4000-8000-000000000001","revision":1,)"
                                           R"("data":{"id":"40000000-0000-4000-8000-000000000001","channel_id":"20000000-0000-4000-8000-000000000002",)"
                                           R"("author_member_id":"30000000-0000-4000-8000-000000000009","client_message_id":"50000000-0000-4000-8000-000000000001",)"
                                           R"("content":"hey <@30000000-0000-4000-8000-000000000001>","revision":1,"cursor":"11",)"
                                           R"("created_at":"2026-11-18T10:00:00Z","edited_at":null,"deleted":false,"attachments":[],)"
                                           R"("mentions":["30000000-0000-4000-8000-000000000001"]}})";

constexpr std::string_view CHANNEL_COUNT = R"({"channel_id":"20000000-0000-4000-8000-000000000002","messages":3})";

} // namespace

TEST_CASE("background polls report mentions and activity, and keep their ranking across restarts")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    TemporaryDatabase database;
    FakeClock clock { JOINED_AT };

    // The first answer is cut short, so the client asks again at once from its cursor.
    seen->poll_answers.push_back(std::format(POLL_BODY, "12", "true", MENTION_FRAME, 5, CHANNEL_COUNT));
    seen->poll_answers.push_back(std::format(POLL_BODY, "15", "false", "", 3, ""));

    {
        Client client { database.options(&clock) };
        client.sign_in(id->origin());
        client.join(guild->origin());

        // Both polls report, and the state loads alongside them, in any order.
        std::vector<GuildActivity> reports;
        bool loaded_state = false;

        while (reports.size() < 2 || !loaded_state) {
            Event event = client.next();

            if (auto* report = std::get_if<GuildActivity>(&event)) {
                reports.push_back(std::move(*report));
            } else {
                REQUIRE(std::holds_alternative<GuildStateChanged>(event));
                loaded_state = true;
            }
        }

        const GuildActivity& activity = reports[0];
        CHECK(activity.origin == guild->origin());
        CHECK(activity.events == 5);
        REQUIRE(activity.channels.size() == 1);
        CHECK(activity.channels[0].messages == 3);
        REQUIRE(activity.notices.size() == 1);
        CHECK(activity.notices[0].type == "message.created");
        CHECK(activity.notices[0].cursor == "11");
        CHECK(activity.notices[0].resource_id == "40000000-0000-4000-8000-000000000001");
        CHECK(activity.notices[0].data.find("hey <@") != std::string::npos);

        // The message itself, read, for notifications.
        REQUIRE(activity.notices[0].message);
        CHECK(activity.notices[0].message->author_member_id == "30000000-0000-4000-8000-000000000009");
        CHECK(activity.notices[0].message->mentions == std::vector<std::string> { "30000000-0000-4000-8000-000000000001" });

        CHECK(reports[1].events == 3);
        CHECK(reports[1].notices.empty());

        // A warm guild is long-polled; the second poll continued from the first answer's cursor.
        auto polls = seen->await_polls(2);
        REQUIRE(polls.size() >= 2);
        CHECK(polls[0].ends_with("&wait=25"));
        CHECK(polls[1] == "after=12&wait=25");

        clock.set("2026-11-20T00:00:00Z");
        client.submit(ViewGuild { .request = { }, .origin = guild->origin() });

        // Handled once the guild's socket is tried; only then is the view surely recorded.
        REQUIRE(Seen::await([&] { return !seen->sockets().empty(); }));
    }

    auto store = storage::Store::open(database.path());
    REQUIRE(store);
    auto loaded = store->load();
    REQUIRE(loaded);
    REQUIRE(loaded->guilds.size() == 1);

    const detail::PollStats& stats = loaded->guilds[0].poll;
    CHECK(stats.poll_cursor == "15");
    // Viewing activated the guild; polling had seen past the state, so it loaded again (cursor 2).
    CHECK(stats.state_cursor == "2");
    CHECK(stats.last_concerning == at(JOINED_AT));
    CHECK(stats.last_viewed == at("2026-11-20T00:00:00Z"));
    CHECK(stats.activity.value == doctest::Approx(8));
    CHECK(stats.relevance.value == doctest::Approx(1));
    CHECK(stats.tier == detail::PollTier::WARM);

    // After a restart, polling resumes from the stored cursor.
    {
        Client restarted { database.options(&clock) };
        auto polls = seen->await_polls(3);
        REQUIRE(polls.size() >= 3);
        CHECK(polls[2].starts_with("after=15&"));
    }
}

TEST_CASE("a guild that dropped the poll cursor's events is polled from its head and loaded again")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    TemporaryDatabase database;
    FakeClock clock { JOINED_AT };

    seen->poll_answers.push_back(std::format(POLL_BODY, "12", "false", "", 1, ""));

    {
        Client client { database.options(&clock) };
        client.sign_in(id->origin());
        client.join(guild->origin());
        static_cast<void>(client.expect_skipping<GuildActivity, GuildStateChanged>());
    }

    int snapshots = seen->snapshot_calls;
    std::size_t before = seen->polls().size();
    seen->resync_polls = 1;

    Client restarted { database.options(&clock) };
    auto polls = seen->await_polls(before + 2);
    REQUIRE(polls.size() >= before + 2);

    // Refused from the stored cursor, then asked again from the head.
    CHECK(polls[before].starts_with("after=12&"));
    CHECK(polls[before + 1].starts_with("after=-&"));

    // Loaded at startup, and once more after the resync.
    auto deadline = std::chrono::steady_clock::now() + 5s;

    while (seen->snapshot_calls < snapshots + 2 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
    }

    CHECK(seen->snapshot_calls >= snapshots + 2);
}

namespace {

std::string event_frame(int cursor, std::string_view type, std::string_view resource, std::string_view data)
{
    return std::format(R"({{"v":1,"op":"event","cursor":"{}","type":"{}","channel_id":null,"resource_id":"{}","revision":null,"data":{}}})",
        cursor, type, resource, data);
}

constexpr std::string_view MESSAGE_DATA = R"({"id":"40000000-0000-4000-8000-000000000002","content":"hi <@m1>","mentions":["m1"]})";

} // namespace

TEST_CASE("viewing a guild opens its socket after the state's cursor and applies its events")
{
    Joined joined;

    // A member joins, a message mentions us (sent twice: delivery is at least once), a member leaves.
    {
        std::scoped_lock lock { joined.seen->mutex };
        joined.seen->ws_frames = {
            event_frame(2, "member.joined", fake_member_id(300), fake_member(300)),
            std::format(R"({{"v":1,"op":"event","cursor":"3","type":"message.created","channel_id":"20000000-0000-4000-8000-000000000002",)"
                        R"("resource_id":"40000000-0000-4000-8000-000000000002","revision":1,"data":{}}})",
                MESSAGE_DATA),
            event_frame(3, "member.removed", fake_member_id(5), "null"),
            event_frame(4, "member.removed", fake_member_id(5), "null"),
        };
    }

    joined.client.submit(ViewGuild { .request = { }, .origin = joined.guild->origin() });

    auto grown = joined.client.expect_skipping<GuildStateChanged, GuildActivity>().state;
    CHECK(grown->members.size() == 251);
    CHECK(grown->members.back().id == fake_member_id(300));
    CHECK(grown->cursor == "2");

    auto message = joined.client.expect_skipping<GuildLiveEvent, GuildActivity>();
    CHECK(message.origin == joined.guild->origin());
    CHECK(message.event.type == "message.created");
    CHECK(message.event.cursor == "3");
    CHECK(message.event.data.find("hi <@m1>") != std::string::npos);

    // Not a whole message (no author, no time): nothing to read.
    CHECK_FALSE(message.event.message);

    // The repeated cursor 3 was skipped; cursor 4 removed member 5.
    auto shrunk = joined.client.expect_skipping<GuildStateChanged, GuildActivity>().state;
    CHECK(shrunk->members.size() == 250);
    CHECK(shrunk->cursor == "4");
    CHECK(std::ranges::find(shrunk->members, fake_member_id(5), &Member::id) == shrunk->members.end());

    // The first state is untouched.
    CHECK(joined.state->members.size() == 250);
    CHECK(joined.seen->sockets() == std::vector<std::string> { "after=1" });
}

TEST_CASE("the last guild state is shown at startup, marked cached, until the guild's own loads")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    TemporaryDatabase database;
    FakeClock clock { JOINED_AT };

    // A member who joins on the socket is saved with the state.
    {
        std::scoped_lock lock { seen->mutex };
        seen->ws_frames = { event_frame(2, "member.joined", fake_member_id(300), fake_member(300)) };
    }

    {
        Client client { database.options(&clock) };
        client.sign_in(id->origin());
        client.join(guild->origin());
        CHECK_FALSE(client.expect<GuildStateChanged>().state->cached);

        client.submit(ViewGuild { .request = { }, .origin = guild->origin() });
        REQUIRE(client.expect_skipping<GuildStateChanged, GuildActivity>().state->members.size() == 251);
    }

    // The guild is down: the saved state is all there is.
    seen->snapshot_down = true;
    Client restarted { database.options(&clock) };

    REQUIRE(restarted.restored.states.size() == 1);
    const auto& cached = restarted.restored.states[0];
    CHECK(cached->cached);
    CHECK(cached->origin == guild->origin());
    CHECK(cached->cursor == "2");
    CHECK(cached->members.size() == 251);
    CHECK(cached->members.back().id == fake_member_id(300));
    CHECK(cached->self.is_owner);
    REQUIRE(cached->channels.size() == 2);
    CHECK(cached->channels[0].overrides.size() == 1);
    CHECK(cached->roles.size() == 2);

    CHECK(restarted.expect_skipping<GuildLoadFailed, AccountUpdated, GuildUpdated>().failure.code == "service_busy");

    // The guild's own state replaces it.
    seen->snapshot_down = false;
    restarted.submit(RefreshGuild { .request = { }, .origin = guild->origin() });

    auto loaded = restarted.expect_skipping<GuildStateChanged, AccountUpdated, GuildUpdated>().state;
    CHECK_FALSE(loaded->cached);
    CHECK(loaded->members.size() == 250);
}

TEST_CASE("a refused resume loads the state again and connects after its cursor")
{
    Joined joined;
    joined.seen->ws_refusals = 1;

    joined.client.submit(ViewGuild { .request = { }, .origin = joined.guild->origin() });

    auto reloaded = joined.client.expect_skipping<GuildStateChanged, GuildActivity>().state;
    CHECK(reloaded->cursor == "2");

    REQUIRE(Seen::await([&] { return joined.seen->sockets().size() >= 2; }));
    CHECK(joined.seen->sockets() == std::vector<std::string> { "after=1", "after=2" });
}

TEST_CASE("a guild is connected while polled or while its socket is ready, and resumes after a drop")
{
    Joined joined;
    std::string origin = joined.guild->origin();
    joined.client.await_connection(origin, GuildConnection::CONNECTED);

    {
        std::scoped_lock lock { joined.seen->mutex };
        joined.seen->ws_frames = { event_frame(2, "member.updated", fake_member_id(3), fake_member(3)) };
    }

    // Going away is not a reason to stop: reconnect after a short backoff.
    joined.seen->ws_close_code = 1001;
    joined.client.submit(ViewGuild { .request = { }, .origin = origin });
    joined.client.await_connection(origin, GuildConnection::DISCONNECTED);

    int seconds = 0;

    REQUIRE(Seen::await([&] {
        joined.clock.set(std::format("2026-11-18T00:{:02}:{:02}Z", seconds / 60, seconds % 60));
        ++seconds;
        joined.client.take_ready();

        auto seen = joined.client.connections(origin);
        return seen.back() == GuildConnection::CONNECTED && seen.size() >= 5;
    }));

    // Polled, then the socket: connecting, ready, closed, ready again.
    CHECK(joined.client.connections(origin) == std::vector {
        GuildConnection::PENDING,
        GuildConnection::CONNECTED,
        GuildConnection::PENDING,
        GuildConnection::CONNECTED,
        GuildConnection::DISCONNECTED,
        GuildConnection::CONNECTED,
    });

    // The reconnect resumes from the last event applied.
    CHECK(joined.seen->sockets() == std::vector<std::string> { "after=1", "after=2" });
}

TEST_CASE("a guild that cannot be reached is disconnected")
{
    Joined joined;
    std::string origin = joined.guild->origin();
    joined.client.await_connection(origin, GuildConnection::CONNECTED);

    joined.guild.reset();

    REQUIRE(advance_until(joined.clock, [&] {
        joined.client.take_ready();
        return joined.client.connections(origin).back() == GuildConnection::DISCONNECTED;
    }, 10s));
}

TEST_CASE("a socket closed for removal ends the guild session")
{
    Joined joined;
    joined.seen->ws_close_code = 4003;

    joined.client.submit(ViewGuild { .request = { }, .origin = joined.guild->origin() });

    CHECK(joined.client.expect_skipping<GuildSessionLost, GuildActivity>().reason.code == "membership_ended");
}

TEST_CASE("a guild out of view for ten minutes closes its socket and goes back to polling")
{
    Joined joined;

    joined.client.submit(ViewGuild { .request = { }, .origin = joined.guild->origin() });
    REQUIRE(Seen::await([&] { return joined.seen->sockets().size() == 1; }));
    std::size_t polls = joined.seen->polls().size();

    // Still viewed recently: nothing changes.
    joined.clock.set("2026-11-18T00:09:00Z");
    std::this_thread::sleep_for(200ms);
    CHECK(joined.seen->ws_ended == 0);
    CHECK(joined.seen->polls().size() == polls);

    joined.clock.set("2026-11-18T00:10:01Z");
    REQUIRE(Seen::await([&] { return joined.seen->ws_ended == 1; }));

    // Polling resumes from the last event applied, after a warm pause.
    joined.clock.set("2026-11-18T00:10:30Z");
    REQUIRE(Seen::await([&] { return joined.seen->polls().size() > polls; }));
    CHECK(joined.seen->polls().back().starts_with("after=1&"));
}

namespace {

SendMessage send_text(const Joined& joined, std::string content)
{
    return SendMessage { .request = { }, .origin = joined.guild->origin(), .channel_id = std::string { CHANNEL }, .content = std::move(content) };
}

std::shared_ptr<const ChannelMessages> open_channel(Joined& joined)
{
    joined.client.submit(OpenChannel { .request = { }, .origin = joined.guild->origin(), .channel_id = std::string { CHANNEL } });
    return joined.client.until<ChannelMessagesChanged>().messages;
}

} // namespace

TEST_CASE("transient failures and slowmode are retried with the same client message ID")
{
    Joined joined;

    {
        std::scoped_lock lock { joined.seen->mutex };
        joined.seen->send_failures = { 503, 429, 503 };
    }

    joined.client.submit(send_text(joined, "persistent"));
    auto queued = joined.client.until<MessageQueued>().message;

    REQUIRE(advance_until(joined.clock, [&] { return joined.seen->sent().size() >= 4; }));
    CHECK(joined.client.until<MessageSent>().client_message_id == queued.client_message_id);
    CHECK(joined.seen->sent() == std::vector<std::string>(4, queued.client_message_id));
}

TEST_CASE("messages in a channel are delivered in order")
{
    Joined joined;

    {
        std::scoped_lock lock { joined.seen->mutex };
        joined.seen->send_failures = { 503 };
    }

    joined.client.submit(send_text(joined, "first"));
    auto first = joined.client.until<MessageQueued>().message.client_message_id;
    joined.client.submit(send_text(joined, "second"));
    auto second = joined.client.until<MessageQueued>().message.client_message_id;

    REQUIRE(advance_until(joined.clock, [&] { return joined.seen->sent().size() >= 3; }));
    CHECK(joined.seen->sent() == std::vector<std::string> { first, first, second });
}

TEST_CASE("unsent messages and drafts survive a restart; failed ones wait for the user")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    TemporaryDatabase database;
    FakeClock clock { JOINED_AT };
    std::string refused;
    std::string waiting;

    {
        std::scoped_lock lock { seen->mutex };
        seen->send_failures = { 403, 503 };
    }

    {
        Client client { database.options(&clock) };
        client.sign_in(id->origin());
        client.submit(JoinGuild { .request = { }, .origin = guild->origin(), .invite = std::nullopt });
        static_cast<void>(client.until<GuildJoined>());

        auto send = [&](std::string content) {
            client.submit(SendMessage { .request = { }, .origin = guild->origin(), .channel_id = std::string { CHANNEL }, .content = std::move(content) });
            return client.until<MessageQueued>().message.client_message_id;
        };

        refused = send("refused");
        waiting = send("waiting");
        REQUIRE(Seen::await([&] { return seen->sent().size() >= 2; }));

        client.submit(SaveDraft { .request = { }, .draft = { .origin = guild->origin(), .channel_id = std::string { CHANNEL }, .content = "half a tho" } });
        client.submit(SaveDraft { .request = { }, .draft = { .origin = guild->origin(), .channel_id = "elsewhere", .content = "gone" } });
        client.submit(SaveDraft { .request = { }, .draft = { .origin = guild->origin(), .channel_id = "elsewhere", .content = "" } });
    }

    Client restarted { database.options(&clock) };

    REQUIRE(restarted.restored.pending.size() == 2);
    CHECK(restarted.restored.pending[0].client_message_id == refused);
    CHECK(restarted.restored.pending[0].state == PendingState::FAILED);
    CHECK(restarted.restored.pending[0].failure_code == "missing_permission");
    CHECK(restarted.restored.pending[1].client_message_id == waiting);
    CHECK(restarted.restored.pending[1].state == PendingState::SENDING);
    CHECK(restarted.restored.pending[1].attempts == 1);

    REQUIRE(restarted.restored.drafts.size() == 1);
    CHECK(restarted.restored.drafts[0].content == "half a tho");

    // The waiting one goes out again; the refused one stays until the user retries it.
    CHECK(restarted.until<MessageSent>().client_message_id == waiting);
    std::this_thread::sleep_for(200ms);
    CHECK(std::ranges::count(seen->sent(), refused) == 1);
}

TEST_CASE("live events reach open channels, and an echo of our own message settles it")
{
    Joined joined;
    seed_messages(*joined.seen, 2);
    open_channel(joined);

    joined.client.submit(ViewGuild { .request = { }, .origin = joined.guild->origin() });
    REQUIRE(Seen::await([&] { return joined.seen->sockets().size() == 1; }));

    {
        std::scoped_lock lock { joined.seen->mutex };
        Seen::FakeMessage message { .id = uuid_for("60000000", 99), .channel_id = std::string { CHANNEL }, .author = std::string { OTHER_AUTHOR },
            .client_message_id = uuid_for("70000000", 99), .content = "live", .revision = 1, .cursor = 99, .deleted = false };
        joined.seen->ws_frames.push_back(std::format(R"({{"v":1,"op":"event","cursor":"{}","type":"message.created","channel_id":"{}",)"
                                                     R"("resource_id":"{}","revision":1,"data":{}}})",
            joined.seen->next_event++, CHANNEL, message.id, fake_message_json(message)));
    }

    auto live = joined.client.until<ChannelMessagesChanged>([](const auto& changed) { return changed.messages->messages.size() == 3; }).messages;
    CHECK(live->messages.back()->content == "live");

    // The guild stores the message and says so on the socket, but the answer to the send is lost.
    joined.seen->lose_send_answer = true;
    joined.client.submit(send_text(joined, "echo"));
    auto queued = joined.client.until<MessageQueued>().message;

    CHECK(joined.client.until<MessageSent>().client_message_id == queued.client_message_id);
    auto settled = joined.client.until<ChannelMessagesChanged>([](const auto& changed) { return changed.messages->pending.empty(); }).messages;
    CHECK(settled->messages.back()->content == "echo");
    CHECK(joined.seen->sent().size() == 1);
}

namespace {

// Writes a file for sending, under the fixture's temporary directory.
std::filesystem::path file_with(const Joined& joined, std::string_view name, std::string_view bytes)
{
    std::filesystem::create_directories(joined.files.directory);
    auto path = joined.files.directory / name;
    std::ofstream { path, std::ios::binary } << bytes;
    return path;
}

std::string read_file(const std::filesystem::path& path)
{
    std::ifstream input { path, std::ios::binary };
    return { std::istreambuf_iterator<char> { input }, std::istreambuf_iterator<char> { } };
}

} // namespace

TEST_CASE("files are uploaded before their message, and again when the uploads expired")
{
    Joined joined;
    joined.seen->reject_attachments_once = true;

    joined.seen->upload_rate_limits = 1;

    SendMessage send = send_text(joined, "");
    send.files = { file_with(joined, "notes.txt", "some notes") };
    joined.client.submit(std::move(send));

    auto queued = joined.client.until<MessageQueued>().message;
    REQUIRE(queued.attachments.size() == 1);
    CHECK(queued.attachments[0].filename == "notes.txt");
    CHECK_FALSE(queued.attachments[0].attachment_id);

    // Rate limited, uploaded, refused as expired, uploaded again, sent.
    REQUIRE(advance_until(joined.clock, [&] { return joined.seen->uploads >= 3 && joined.seen->sent().size() >= 2; }));
    auto sent = joined.client.until<MessageSent>().message;
    REQUIRE(sent.attachments.size() == 1);
    CHECK(sent.attachments[0].filename == "notes.txt");
    CHECK_FALSE(sent.content);

    std::scoped_lock lock { joined.seen->mutex };
    CHECK(joined.seen->files.at(sent.attachments[0].id).bytes == "some notes");
}

TEST_CASE("attachments download into the cache with the guild session")
{
    Joined joined;

    {
        std::scoped_lock lock { joined.seen->mutex };
        joined.seen->files[uuid_for("90000000", 1)] = Seen::FakeFile { "photo.png", std::string { "\x89PNG fake bytes", 15 } };
    }

    joined.client.submit(FetchAttachment { .request = { }, .origin = joined.guild->origin(), .attachment_id = uuid_for("90000000", 1) });
    auto ready = joined.client.until<AttachmentReady>();
    CHECK(read_file(ready.path) == std::string { "\x89PNG fake bytes", 15 });
    CHECK(ready.path.parent_path().parent_path() == joined.files.directory / "cache" / "attachments");

#if !defined(_WIN32)
    using std::filesystem::perms;
    CHECK((std::filesystem::status(ready.path).permissions() & perms::all) == (perms::owner_read | perms::owner_write));

    // Every folder the download made, too.
    for (auto folder = ready.path.parent_path(); folder != joined.files.directory; folder = folder.parent_path()) {
        CHECK((std::filesystem::status(folder).permissions() & perms::all) == perms::owner_all);
    }
#endif

    // Fetched once per run.
    joined.client.submit(FetchAttachment { .request = { }, .origin = joined.guild->origin(), .attachment_id = uuid_for("90000000", 1) });
    CHECK(joined.client.until<AttachmentReady>().path == ready.path);
    CHECK(joined.seen->downloads == 1);

    // A missing one leaves nothing behind.
    std::string missing = uuid_for("90000000", 2);
    joined.client.submit(FetchAttachment { .request = { }, .origin = joined.guild->origin(), .attachment_id = missing });
    CHECK(joined.client.until<AttachmentFailed>().failure.code == "attachment_not_found");
    CHECK_FALSE(std::filesystem::exists(ready.path.parent_path() / missing));
    CHECK_FALSE(std::filesystem::exists(ready.path.parent_path() / (missing + ".part")));
}

TEST_CASE("a part of an attachment downloads into a file of its own")
{
    Joined joined;
    std::string id = uuid_for("90000000", 1);

    {
        std::scoped_lock lock { joined.seen->mutex };
        joined.seen->files[id] = Seen::FakeFile { "clip.mp4", "0123456789" };
    }

    auto fetch = [&](std::uint64_t offset, std::uint64_t length) {
        joined.client.submit(FetchAttachmentPart { .request = { }, .origin = joined.guild->origin(), .attachment_id = id, .offset = offset, .length = length });
    };

    fetch(0, 4);
    auto start = joined.client.until<AttachmentReady>();
    CHECK(read_file(start.path) == "0123");

    // Up to the end, however long the part asked for.
    fetch(7, 100);
    auto end = joined.client.until<AttachmentReady>();
    CHECK(read_file(end.path) == "789");
    CHECK(start.path != end.path);

    // Clean-up takes the ones nobody removed, and none passes for the attachment itself.
    CHECK(start.path.extension() == ".part");
    joined.client.submit(FetchAttachment { .request = { }, .origin = joined.guild->origin(), .attachment_id = id });
    CHECK(read_file(joined.client.until<AttachmentReady>().path) == "0123456789");

    fetch(10, 1);
    CHECK_FALSE(joined.client.until<AttachmentFailed>().failure.code.empty());

    for (std::uint64_t length : { std::uint64_t { 0 }, MAX_ATTACHMENT_PART_BYTES + 1 }) {
        fetch(0, length);
        CHECK(joined.client.until<AttachmentFailed>().failure.code == "invalid_input");
    }
}

TEST_CASE("an opened channel shows its cached history until the guild answers")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    auto guild = guild_server(seen);
    TemporaryDatabase database;
    FakeClock clock { JOINED_AT };
    seed_messages(*seen, 60);

    auto open = [&](Client& client) {
        client.submit(OpenChannel { .request = { }, .origin = guild->origin(), .channel_id = std::string { CHANNEL } });
    };

    {
        Client client { database.options(&clock) };
        client.sign_in(id->origin());
        client.submit(JoinGuild { .request = { }, .origin = guild->origin(), .invite = std::nullopt });
        static_cast<void>(client.until<GuildJoined>());

        open(client);
        CHECK_FALSE(client.until<ChannelMessagesChanged>().messages->cached);
    }

    // The guild cannot serve history now: the cache still can.
    seen->history_down = true;
    Client restarted { database.options(&clock) };
    open(restarted);

    // The cache and the guild's refusal answer in either order.
    std::shared_ptr<const ChannelMessages> cached;
    std::optional<Failure> refused;

    while (!cached || !refused) {
        Event event = restarted.next();

        if (auto* changed = std::get_if<ChannelMessagesChanged>(&event)) {
            cached = changed->messages;
        } else if (auto* failed = std::get_if<ChannelMessagesFailed>(&event)) {
            refused = failed->failure;
        }
    }

    CHECK(cached->cached);
    REQUIRE(cached->messages.size() == 50);
    CHECK(cached->messages.back()->content == "message 60");
    CHECK(cached->has_older);
    CHECK(refused->code == "service_busy");

    // Once the guild answers, its page replaces the cached one.
    seen->history_down = false;
    seed_messages(*seen, 0);
    {
        std::scoped_lock lock { seen->mutex };
        seen->messages.push_back(Seen::FakeMessage { .id = uuid_for("60000000", 61), .channel_id = std::string { CHANNEL },
            .author = std::string { OTHER_AUTHOR }, .client_message_id = uuid_for("70000000", 61), .content = "message 61", .revision = 1,
            .cursor = 61, .deleted = false });
    }

    open(restarted);
    auto fresh = restarted.until<ChannelMessagesChanged>([](const auto& changed) { return !changed.messages->cached; }).messages;
    CHECK(fresh->messages.back()->content == "message 61");
    CHECK(fresh->messages.size() == 50);
}

namespace {

const DebugEntry& entry_where(const std::vector<DebugEntry>& entries, auto predicate)
{
    auto found = std::ranges::find_if(entries, predicate);
    REQUIRE(found != entries.end());
    return *found;
}

} // namespace

TEST_CASE("the debug log records commands, events and HTTP exchanges, with secrets redacted")
{
    auto seen = std::make_shared<Seen>();
    auto id = id_server(seen);
    FakeClock clock { JOINED_AT };

    Client client { ClientOptions { .allow_loopback_http = true, .database = std::nullopt, .clock = &clock, .cache = std::nullopt, .debug = true } };
    client.core().set_debug_recording(true);
    client.sign_in(id->origin());

    auto entries = client.core().debug_entries();

    const auto& command = entry_where(entries, [](const DebugEntry& entry) { return entry.summary.starts_with("SignIn #"); });
    CHECK(command.raw.find("\"password\": \"<redacted>\"") != std::string::npos);

    const auto& answer = entry_where(entries, [](const DebugEntry& entry) { return entry.summary.starts_with("SignedIn #"); });
    CHECK(answer.answers == command.id);

    const auto& login = entry_where(entries, [](const DebugEntry& entry) { return entry.summary.starts_with("POST ") && entry.summary.ends_with("/api/v1/auth/login"); });
    const auto& logged_in = entry_where(entries, [&](const DebugEntry& entry) { return entry.answers == login.id; });
    CHECK(logged_in.raw.find("\"token\": \"<redacted>\"") != std::string::npos);

    const auto& me = entry_where(entries, [](const DebugEntry& entry) { return entry.summary.starts_with("GET ") && entry.summary.ends_with("/api/v1/me"); });
    CHECK(me.raw.find("Authorization: <redacted>") != std::string::npos);

    // No secret anywhere.
    for (const auto& entry : entries) {
        CHECK(entry.raw.find("correct horse") == std::string::npos);
        CHECK(entry.raw.find("id-token") == std::string::npos);
    }

    CHECK(client.core().debug_entries(entries.back().id).empty());

    // Without debug capture nothing is kept.
    Client quiet;
    CHECK(quiet.core().debug_entries().empty());
}
