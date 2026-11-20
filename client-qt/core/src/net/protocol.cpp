// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/protocol.hpp"

#include "net/api.hpp"

#include <chrono>
#include <format>

namespace binguschat::core::net {

namespace {

    using namespace std::chrono_literals;

    constexpr std::size_t MAX_DISCOVERY_BYTES = 64 * 1024;
    constexpr std::chrono::milliseconds DISCOVERY_TIMEOUT = 10s;

    // A held poll answers by the end of its wait; this covers the exchange around it.
    constexpr std::chrono::milliseconds POLL_TIMEOUT_MARGIN = 20s;

} // namespace

namespace id_api {

    HttpRequest login(const std::string& issuer, const LoginBody& body)
    {
        return api_request(HttpMethod::POST, issuer + "/api/v1/auth/login", body);
    }

    HttpRequest me(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = api_request(HttpMethod::GET, issuer + "/api/v1/me");
        authorize(request, token);
        return request;
    }

    HttpRequest guild_admission(const std::string& issuer, const std::string& token, const AdmissionBody& body)
    {
        HttpRequest request = api_request(HttpMethod::POST, issuer + "/api/v1/auth/guild-admission", body);
        authorize(request, token);
        return request;
    }

} // namespace id_api

namespace guild_api {

    HttpRequest discovery(const std::string& origin)
    {
        HttpRequest request = api_request(HttpMethod::GET, origin + "/.well-known/binguschat-guild");
        request.timeout = DISCOVERY_TIMEOUT;
        request.max_response_bytes = MAX_DISCOVERY_BYTES;
        return request;
    }

    HttpRequest create_challenge(const std::string& origin)
    {
        return api_request(HttpMethod::POST, origin + "/api/v1/auth/challenges");
    }

    HttpRequest create_session(const std::string& origin, const CreateSessionBody& body)
    {
        return api_request(HttpMethod::POST, origin + "/api/v1/auth/sessions", body);
    }

    HttpRequest snapshot(const std::string& origin)
    {
        return api_request(HttpMethod::GET, origin + "/api/v1/snapshot");
    }

    HttpRequest members(const std::string& origin, const std::optional<std::string>& after)
    {
        // Member IDs are UUIDs, so they need no escaping in the query.
        std::string url = std::format("{}/api/v1/members?limit={}", origin, MEMBER_PAGE_SIZE);

        if (after) {
            url += "&after=" + *after;
        }

        return api_request(HttpMethod::GET, std::move(url));
    }

    HttpRequest renew_session(const std::string& origin)
    {
        return api_request(HttpMethod::POST, origin + "/api/v1/auth/sessions/renew");
    }

    HttpRequest revalidate_session(const std::string& origin, const ProofBody& body)
    {
        return api_request(HttpMethod::POST, origin + "/api/v1/auth/sessions/revalidate", body);
    }

    HttpRequest messages(const std::string& origin, const std::string& channel_id, const std::optional<std::string>& before,
        const std::optional<std::string>& after, int limit)
    {
        std::string url = std::format("{}/api/v1/channels/{}/messages?limit={}", origin, channel_id, limit);

        if (before) {
            url += "&before=" + *before;
        }

        if (after) {
            url += "&after=" + *after;
        }

        return api_request(HttpMethod::GET, std::move(url));
    }

    HttpRequest send_message(const std::string& origin, const std::string& channel_id, const SendMessageBody& body)
    {
        return api_request(HttpMethod::POST, std::format("{}/api/v1/channels/{}/messages", origin, channel_id), body);
    }

    HttpRequest edit_message(const std::string& origin, const std::string& channel_id, const std::string& message_id,
        const EditMessageBody& body)
    {
        return api_request(HttpMethod::PATCH, std::format("{}/api/v1/channels/{}/messages/{}", origin, channel_id, message_id), body);
    }

    HttpRequest delete_message(const std::string& origin, const std::string& channel_id, const std::string& message_id)
    {
        return api_request(HttpMethod::DELETE_, std::format("{}/api/v1/channels/{}/messages/{}", origin, channel_id, message_id));
    }

    HttpRequest poll(const std::string& origin, const std::optional<std::string>& after, std::chrono::seconds wait)
    {
        // Cursors are checked to be decimal digits before they are stored, so they need no escaping.
        std::string url = std::format("{}/api/v1/events/poll?wait={}", origin, wait.count());

        if (after) {
            url += "&after=" + *after;
        }

        HttpRequest request = api_request(HttpMethod::GET, std::move(url));
        request.timeout = wait + POLL_TIMEOUT_MARGIN;
        return request;
    }

} // namespace guild_api

} // namespace binguschat::core::net
