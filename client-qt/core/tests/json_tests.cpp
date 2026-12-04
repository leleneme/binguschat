// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "net/json.hpp"

#include <doctest/doctest.h>

#include <optional>
#include <string>

using namespace binguschat::core::net;

namespace json_tests {

struct Member {
    std::string id;
    std::string display_name;
    std::optional<std::string> nickname;
};

} // namespace json_tests

using namespace json_tests;

TEST_CASE("JSON ignores unknown keys and needs only the required members")
{
    CHECK(parse_json<Member>(R"({"id":"m1","display_name":"B","future":{"x":1}})"));
    CHECK(parse_json<Member>(R"({"id":"m1","display_name":"B"})")->nickname == std::nullopt);
    CHECK(parse_json<Member>(R"({"id":"m1","display_name":"B","nickname":null})")->nickname == std::nullopt);

    auto missing = parse_json<Member>(R"({"id":"m1"})");
    REQUIRE_FALSE(missing);
    CHECK(missing.error().message.contains("display_name"));
}
