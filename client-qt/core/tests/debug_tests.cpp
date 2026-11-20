// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "debug_log.hpp"

#include <doctest/doctest.h>

#include <string>

using namespace binguschat::core;
using namespace binguschat::core::detail;

TEST_CASE("secret members are redacted and nothing else changes")
{
    CHECK(redact_json(R"({"login":"astra","password":"correct horse"})") == R"({"login":"astra","password":"<redacted>"})");
    CHECK(redact_json(R"({"token" : "a\"b", "n":12345678901234567890})") == R"({"token" : "<redacted>", "n":12345678901234567890})");
    CHECK(redact_json(R"([{"session":{"proof":"p"}},{"token":null}])") == R"([{"session":{"proof":"<redacted>"}},{"token":null}])");

    // Only member names count, not values that happen to say "token".
    CHECK(redact_json(R"({"kind":"token","note":"password"})") == R"({"kind":"token","note":"password"})");

    // Not JSON, or cut short: passed through.
    CHECK(redact_json("plain text") == "plain text");
    CHECK(redact_json(R"({"password":"never ends)") == R"({"password":"never ends)");
}

TEST_CASE("debug JSON is pretty-printed only when it is JSON")
{
    CHECK(debug_json(R"({"a":1})") == "{\n   \"a\": 1\n}");
    CHECK(debug_json("not { json") == "not { json");
    CHECK(debug_json("").empty());
}

TEST_CASE("the debug log keeps the newest entries and cuts large ones")
{
    DebugLog log;

    for (std::size_t i = 0; i < DEBUG_MAX_ENTRIES + 10; ++i) {
        log.add(DebugEntry { .id = 0, .at = { }, .channel = DebugChannel::CORE, .direction = DebugDirection::SENT, .kind = "Command",
            .summary = "x", .answers = std::nullopt, .metadata = { }, .raw = i == DEBUG_MAX_ENTRIES + 9 ? std::string(DEBUG_MAX_RAW_BYTES + 5, 'a') : "" });
    }

    auto all = log.after(0);
    REQUIRE(all.size() == DEBUG_MAX_ENTRIES);
    CHECK(all.front().id == 11);
    CHECK(all.back().raw.size() < DEBUG_MAX_RAW_BYTES + 40);
    CHECK(all.back().raw.ends_with("bytes in all)"));

    CHECK(log.after(all.back().id).empty());
    CHECK(log.after(all.back().id - 2).size() == 2);

    log.command_sent(7, 42);
    CHECK(log.command_entry(7) == 42);
    CHECK_FALSE(log.command_entry(8));

    CHECK(short_type_name("binguschat::core::SignIn") == "SignIn");
}
