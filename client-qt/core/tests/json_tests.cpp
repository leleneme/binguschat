// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/json.hpp"

#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <vector>

using namespace binguschat::core::net;

namespace json_tests {

struct Member {
    std::string id;
    std::string display_name;
    int rank = 0;
    std::optional<std::string> nickname;
    std::vector<std::string> roles;

    bool operator==(const Member&) const = default;
};

} // namespace json_tests

using namespace json_tests;

TEST_CASE("JSON maps snake_case keys onto struct members")
{
    auto member = parse_json<Member>(
        R"({"id":"m1","display_name":"Bingus","rank":2,"nickname":"bing","roles":["a","b"]})");

    REQUIRE(member);
    CHECK(member->id == "m1");
    CHECK(member->display_name == "Bingus");
    CHECK(member->rank == 2);
    CHECK(member->nickname == "bing");
    CHECK(member->roles == std::vector<std::string> { "a", "b" });
}

TEST_CASE("JSON ignores unknown keys so servers can add fields")
{
    auto member = parse_json<Member>(R"({"id":"m1","display_name":"B","rank":1,"roles":[],"future":{"x":1}})");

    REQUIRE(member);
    CHECK(member->id == "m1");
}

TEST_CASE("JSON optional members may be missing or null, required ones may not")
{
    CHECK(parse_json<Member>(R"({"id":"m1","display_name":"B","rank":1,"roles":[]})")->nickname == std::nullopt);
    CHECK(parse_json<Member>(R"({"id":"m1","display_name":"B","rank":1,"roles":[],"nickname":null})")->nickname == std::nullopt);

    auto missing = parse_json<Member>(R"({"id":"m1","rank":1,"roles":[]})");
    REQUIRE_FALSE(missing);
    CHECK(missing.error().message.contains("display_name"));
}

TEST_CASE("JSON rejects malformed input and wrong types")
{
    CHECK_FALSE(parse_json<Member>(R"({"id":"m1",)"));
    CHECK_FALSE(parse_json<Member>(R"({"id":1,"display_name":"B","rank":1,"roles":[]})"));
    CHECK_FALSE(parse_json<Member>(""));
}

TEST_CASE("JSON written by to_json reads back the same")
{
    Member member { .id = "m2", .display_name = "Quote \" and \\", .rank = 5, .nickname = std::nullopt, .roles = { "x" } };

    auto again = parse_json<Member>(to_json(member));

    REQUIRE(again);
    CHECK(*again == member);
}
