// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/origin.hpp"
#include "net/timestamp.hpp"

#include <doctest/doctest.h>

#include <chrono>

using namespace binguschat::core;
using namespace binguschat::core::net;

namespace {

constexpr OriginPolicy STRICT { };
constexpr OriginPolicy LOOPBACK { .allow_loopback_http = true };

std::string canonical(std::string_view input, OriginPolicy policy = STRICT)
{
    auto origin = canonical_origin(input, policy);
    return origin ? *origin : "error: " + origin.error();
}

} // namespace

TEST_CASE("origins normalize what users type")
{
    CHECK(canonical("Guild.Example") == "https://guild.example");
    CHECK(canonical("https://guild.example/") == "https://guild.example");
    CHECK(canonical("HTTPS://GUILD.EXAMPLE:443") == "https://guild.example");
    CHECK(canonical("guild.example:8443") == "https://guild.example:8443");
    CHECK(canonical("https://[::1]:8443") == "https://[::1]:8443");
    CHECK(canonical("https://192.0.2.7") == "https://192.0.2.7");
}

TEST_CASE("origins reject anything beyond scheme, host and port")
{
    CHECK_FALSE(canonical_origin("http://guild.example", STRICT));
    CHECK_FALSE(canonical_origin("https://guild.example/path", STRICT));
    CHECK_FALSE(canonical_origin("https://guild.example/?q=1", STRICT));
    CHECK_FALSE(canonical_origin("https://guild.example/#top", STRICT));
    CHECK_FALSE(canonical_origin("https://user@guild.example", STRICT));
    CHECK_FALSE(canonical_origin("https://guild..example", STRICT));
    CHECK_FALSE(canonical_origin("https://-guild.example", STRICT));
    CHECK_FALSE(canonical_origin("https://guild.example.", STRICT));
    CHECK_FALSE(canonical_origin("https://guïld.example", STRICT));
    CHECK_FALSE(canonical_origin("ftp://guild.example", STRICT));
    CHECK_FALSE(canonical_origin("", STRICT));
}

TEST_CASE("canonical means exactly the normalized spelling")
{
    CHECK(is_canonical_origin("https://guild.example", STRICT));
    CHECK(is_canonical_origin("https://guild.example:8443", STRICT));
    CHECK_FALSE(is_canonical_origin("https://guild.example/", STRICT));
    CHECK_FALSE(is_canonical_origin("https://Guild.example", STRICT));
    CHECK_FALSE(is_canonical_origin("https://guild.example:443", STRICT));
    CHECK_FALSE(is_canonical_origin("guild.example", STRICT));
}

TEST_CASE("plain http is allowed only for loopback, and only when the policy says so")
{
    CHECK_FALSE(canonical_origin("http://127.0.0.1:8080", STRICT));
    CHECK(canonical("http://127.0.0.1:8080", LOOPBACK) == "http://127.0.0.1:8080");
    CHECK(canonical("http://localhost:80", LOOPBACK) == "http://localhost");
    CHECK_FALSE(canonical_origin("http://guild.example", LOOPBACK));
}

TEST_CASE("timestamps parse the servers' RFC 3339 forms")
{
    using namespace std::chrono;

    auto base = sys_days { year { 2026 } / November / 18 } + hours { 12 } + minutes { 34 } + seconds { 56 };

    CHECK(parse_timestamp("2026-11-18T12:34:56Z") == WallTime { base });
    CHECK(parse_timestamp("2026-11-18T12:34:56.1234567+00:00") == WallTime { base } + milliseconds { 123 });
    CHECK(parse_timestamp("2026-11-18T09:34:56-03:00") == WallTime { base });

    CHECK_FALSE(parse_timestamp("2026-11-18 12:34:56Z"));
    CHECK_FALSE(parse_timestamp("2026-11-18T12:34:56"));
    CHECK_FALSE(parse_timestamp("2026-02-30T00:00:00Z"));
    CHECK_FALSE(parse_timestamp("2026-11-18T12:34:56Zjunk"));
    CHECK_FALSE(parse_timestamp(""));
}
