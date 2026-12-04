// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "test_server.hpp"

#include "net/api.hpp"
#include "net/http_client.hpp"

#include <doctest/doctest.h>

#include <string>
#include <variant>

using namespace binguschat::core::net;
using binguschat::test::run;
using binguschat::test::TestServer;

namespace api_tests {

struct Thing {
    std::string id;
    int count = 0;
};

struct WrongShape {
    std::string missing_field;
};

} // namespace api_tests

using namespace api_tests;

TEST_CASE("API errors become problems, with or without the error envelope")
{
    struct Row {
        const char* path;
        int status;
        const char* code;
        bool envelope;
    };

    constexpr Row ROWS[] = { { "/api/error", 403, "forbidden", true }, { "/api/html", 502, "unexpected_response", false } };

    TestServer server;
    HttpClient client;

    for (const auto& row : ROWS) {
        INFO(row.path);

        auto thing = decode_response<Thing>(run(client, api_request(HttpMethod::GET, server.url(row.path))));

        REQUIRE_FALSE(thing);
        auto* problem = std::get_if<ApiProblem>(&thing.error());
        REQUIRE(problem != nullptr);
        CHECK(problem->status == row.status);
        CHECK(problem->error.code == row.code);

        if (row.envelope) {
            REQUIRE(problem->error.details.size() == 1);
            CHECK(problem->error.details[0].field == "name");
            CHECK(problem->retry_after == std::chrono::seconds { 7 });
        }
    }
}

TEST_CASE("API success bodies of the wrong shape are JSON errors")
{
    TestServer server;
    HttpClient client;

    auto wrong = decode_response<WrongShape>(run(client, api_request(HttpMethod::GET, server.url("/api/thing"))));

    REQUIRE_FALSE(wrong);
    CHECK(std::holds_alternative<JsonError>(wrong.error()));
}

TEST_CASE("API requests with a body carry JSON and its content type")
{
    TestServer server;
    HttpClient client;

    auto echoed = decode_response<Thing>(
        run(client, api_request(HttpMethod::POST, server.url("/echo"), Thing { .id = "new", .count = 9 })));

    REQUIRE(echoed);
    CHECK(echoed->id == "new");
    CHECK(echoed->count == 9);
}
