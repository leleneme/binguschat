// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "net/http.hpp"

#include <cstdint>
#include <optional>
#include <string>

// The ID and guild endpoints the client uses, as request builders and JSON shapes. Field names match
// the servers' snake_case JSON; timestamps stay strings here and are parsed by the caller.
namespace binguschat::core::net::id_api {

struct LoginBody {
    std::string login;
    std::string password;
};

struct LoginResponse {
    std::string session_id;
    std::string token;
    std::string expires_at;
};

struct MeResponse {
    std::string id;
    std::string issuer;
    std::string username;
    std::string display_name;
    std::string bio;
    std::optional<std::string> avatar;
    std::int64_t profile_version = 0;
    std::string email;
    bool email_verified = false;
    bool activation_pending = false;
    std::string session_id;
    std::string expires_at;
};

struct AdmissionBody {
    std::string guild;
    std::string challenge;
};

struct AdmissionResponse {
    std::string proof;
};

[[nodiscard]] HttpRequest login(const std::string& issuer, const LoginBody& body);
[[nodiscard]] HttpRequest me(const std::string& issuer, const std::string& token);
[[nodiscard]] HttpRequest guild_admission(const std::string& issuer, const std::string& token, const AdmissionBody& body);

} // namespace binguschat::core::net::id_api

namespace binguschat::core::net::guild_api {

inline constexpr int PROTOCOL_VERSION = 1;

struct Discovery {
    std::string origin;
    std::string guild_id;
    int protocol_version = 0;
    std::string membership;
    int identity_freshness_days = 0;
    int identity_grace_days = 0;
};

struct Challenge {
    std::string challenge;
    std::string expires_at;
};

struct CreateSessionBody {
    std::string proof;
    std::optional<std::string> invite;
};

struct ProofBody {
    std::string proof;
};

struct Session {
    std::optional<std::string> token;
    std::string session_id;
    std::string member_id;
    std::string idle_expires_at;
    std::string identity_revalidate_at;
    std::string identity_hard_expires_at;
    bool revalidation_due = false;
};

// Small and quick: discovery runs on every initial connection.
[[nodiscard]] HttpRequest discovery(const std::string& origin);
[[nodiscard]] HttpRequest create_challenge(const std::string& origin);
[[nodiscard]] HttpRequest create_session(const std::string& origin, const CreateSessionBody& body);

// The requests below need the guild session; the coordinator's guild-call path adds it.

// Extends the session's inactivity deadline.
[[nodiscard]] HttpRequest renew_session(const std::string& origin);

// Resets identity freshness with a fresh proof; may return a replacement token.
[[nodiscard]] HttpRequest revalidate_session(const std::string& origin, const ProofBody& body);

} // namespace binguschat::core::net::guild_api
