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

    void authorize(HttpRequest& request, const std::string& token)
    {
        request.headers.push_back({ "Authorization", std::format("Bearer {}", token) });
    }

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

    HttpRequest renew_session(const std::string& origin, const std::string& token)
    {
        HttpRequest request = api_request(HttpMethod::POST, origin + "/api/v1/auth/sessions/renew");
        authorize(request, token);
        return request;
    }

    HttpRequest revalidate_session(const std::string& origin, const std::string& token, const ProofBody& body)
    {
        HttpRequest request = api_request(HttpMethod::POST, origin + "/api/v1/auth/sessions/revalidate", body);
        authorize(request, token);
        return request;
    }

} // namespace guild_api

} // namespace binguschat::core::net
