// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "test_server.hpp"

#include "net/http_client.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <thread>

using namespace binguschat::core;
using namespace binguschat::core::net;
using namespace std::chrono_literals;
using binguschat::test::run;
using binguschat::test::TestServer;

namespace {

HttpRequest get(std::string url)
{
    HttpRequest request;
    request.url = std::move(url);
    return request;
}

std::optional<HttpErrorKind> error_kind(const HttpResult& result)
{
    return result ? std::nullopt : std::optional { result.error().kind };
}

} // namespace

TEST_CASE("HTTP refuses plain http to hosts other than loopback, without connecting")
{
    HttpClient client;

    CHECK(error_kind(run(client, get("http://example.com/"))) == HttpErrorKind::INSECURE_URL);
    CHECK(error_kind(run(client, get("http://10.0.0.1/"))) == HttpErrorKind::INSECURE_URL);
}

TEST_CASE("HTTP rejects malformed requests before sending")
{
    HttpClient client;

    CHECK(error_kind(run(client, get("not a url"))) == HttpErrorKind::INVALID_REQUEST);
    CHECK(error_kind(run(client, get("ftp://127.0.0.1/"))) == HttpErrorKind::INVALID_REQUEST);
    CHECK(error_kind(run(client, get("https://user:secret@example.com/"))) == HttpErrorKind::INVALID_REQUEST);

    HttpRequest injected = get("http://127.0.0.1:1/");
    injected.headers = { { "X-Evil", "a\r\nHost: elsewhere" } };
    CHECK(error_kind(run(client, std::move(injected))) == HttpErrorKind::INVALID_REQUEST);

    HttpRequest bad_name = get("http://127.0.0.1:1/");
    bad_name.headers = { { "Bad Name", "x" } };
    CHECK(error_kind(run(client, std::move(bad_name))) == HttpErrorKind::INVALID_REQUEST);
}

TEST_CASE("HTTP stops reading responses over the size limit")
{
    TestServer server;
    HttpClient client;

    HttpRequest request = get(server.url("/big"));
    request.max_response_bytes = 1024;

    CHECK(error_kind(run(client, std::move(request))) == HttpErrorKind::TOO_LARGE);
}

TEST_CASE("HTTP times out slow responses")
{
    TestServer server;
    HttpClient client;

    HttpRequest request = get(server.url("/slow"));
    request.timeout = 200ms;

    auto started = Clock::now();
    CHECK(error_kind(run(client, std::move(request))) == HttpErrorKind::TIMEOUT);
    CHECK(Clock::now() - started < 2s);
}

TEST_CASE("HTTP cancel completes a running request with CANCELLED")
{
    TestServer server;
    HttpClient client;

    auto promise = std::make_shared<std::promise<HttpResult>>();
    auto future = promise->get_future();
    auto id = client.start(get(server.url("/slow")), [promise](HttpResult result) { promise->set_value(std::move(result)); });
    REQUIRE(id);

    std::this_thread::sleep_for(50ms);
    client.cancel(*id);

    REQUIRE(future.wait_for(2s) == std::future_status::ready);
    CHECK(error_kind(future.get()) == HttpErrorKind::CANCELLED);
}

TEST_CASE("HTTP requests still running when the client stops get SHUTDOWN")
{
    TestServer server;
    auto promise = std::make_shared<std::promise<HttpResult>>();
    auto future = promise->get_future();

    {
        HttpClient client;
        REQUIRE(client.start(get(server.url("/slow")), [promise](HttpResult result) { promise->set_value(std::move(result)); }));
        std::this_thread::sleep_for(50ms);
    }

    REQUIRE(future.wait_for(0s) == std::future_status::ready);
    CHECK(error_kind(future.get()) == HttpErrorKind::SHUTDOWN);
}

TEST_CASE("HTTP completions may start new requests")
{
    TestServer server;
    HttpClient client;

    auto promise = std::make_shared<std::promise<HttpResult>>();
    auto future = promise->get_future();
    std::string second = server.url("/hello");

    REQUIRE(client.start(get(server.url("/hello")), [&client, second, promise](HttpResult) {
        auto started = client.start(get(second), [promise](HttpResult result) { promise->set_value(std::move(result)); });
        CHECK(started);
    }));

    REQUIRE(future.wait_for(5s) == std::future_status::ready);
    CHECK(future.get()->body == "hello");
}
