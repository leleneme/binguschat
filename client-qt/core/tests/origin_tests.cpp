// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/origin.hpp"
#include "net/timestamp.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <string_view>

using namespace binguschat::core;
using namespace binguschat::core::net;

namespace {

constexpr OriginPolicy STRICT { };
constexpr OriginPolicy LOOPBACK { .allow_loopback_http = true };

struct OriginCase {
    std::string_view input;
    OriginPolicy policy;

    // Empty when the input must be rejected.
    std::string_view canonical;
};

constexpr std::string_view REJECTED;

constexpr OriginCase ORIGINS[] = {
    { "Guild.Example", STRICT, "https://guild.example" },
    { "https://guild.example/", STRICT, "https://guild.example" },
    { "HTTPS://GUILD.EXAMPLE:443", STRICT, "https://guild.example" },
    { "guild.example:8443", STRICT, "https://guild.example:8443" },
    { "https://[::1]:8443", STRICT, "https://[::1]:8443" },
    { "https://192.0.2.7", STRICT, "https://192.0.2.7" },
    { "http://127.0.0.1:8080", LOOPBACK, "http://127.0.0.1:8080" },
    { "http://localhost:80", LOOPBACK, "http://localhost" },

    { "http://guild.example", STRICT, REJECTED },
    { "https://guild.example/path", STRICT, REJECTED },
    { "https://guild.example/?q=1", STRICT, REJECTED },
    { "https://guild.example/#top", STRICT, REJECTED },
    { "https://user@guild.example", STRICT, REJECTED },
    { "https://guild..example", STRICT, REJECTED },
    { "https://-guild.example", STRICT, REJECTED },
    { "https://guild.example.", STRICT, REJECTED },
    { "https://guïld.example", STRICT, REJECTED },
    { "ftp://guild.example", STRICT, REJECTED },
    { "", STRICT, REJECTED },
    { "http://127.0.0.1:8080", STRICT, REJECTED },
    { "http://guild.example", LOOPBACK, REJECTED },
};

struct CanonicalCase {
    std::string_view input;
    bool canonical;
};

constexpr CanonicalCase CANONICAL[] = {
    { "https://guild.example", true },
    { "https://guild.example:8443", true },
    { "https://guild.example/", false },
    { "https://Guild.example", false },
    { "https://guild.example:443", false },
    { "guild.example", false },
};

} // namespace

TEST_CASE("origins normalize what users type, reject anything beyond scheme, host and port, and canonical means the normalized spelling")
{
    for (const auto& row : ORIGINS) {
        INFO(row.input);

        auto origin = canonical_origin(row.input, row.policy);

        REQUIRE(origin.has_value() == !row.canonical.empty());

        if (origin) {
            CHECK(*origin == row.canonical);
        }
    }

    for (const auto& row : CANONICAL) {
        INFO(row.input);
        CHECK(is_canonical_origin(row.input, STRICT) == row.canonical);
    }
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
