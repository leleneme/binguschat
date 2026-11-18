// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "net/http.hpp"
#include "net/http_client.hpp"

#include <httplib.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace binguschat::test {

// An HTTP server on a random loopback port, with fixed routes for the network tests:
//   GET /hello            200 "hello", header X-Test: yes
//   POST /echo            200 with the request body, content type and X-Custom header echoed
//   PUT|PATCH|DELETE /method   200 "<METHOD>:<body>"
//   GET /big              200 with 4096 bytes
//   GET /slow             200 "late" after up to 5 s (cut short when the server shuts down)
//   GET /api/thing        200 {"id":"abc","count":3,"extra":true}
//   DELETE /api/thing     204
//   GET /api/error        403 API error envelope, Retry-After: 7
//   GET /api/html         502 with an HTML body
class TestServer {
public:
    TestServer();
    ~TestServer();

    TestServer(const TestServer&) = delete;
    TestServer& operator=(const TestServer&) = delete;
    TestServer(TestServer&&) = delete;
    TestServer& operator=(TestServer&&) = delete;

    [[nodiscard]] std::string url(std::string_view path) const;

private:
    httplib::Server server_;
    int port_ = 0;
    std::mutex mutex_;
    std::condition_variable released_;
    bool releasing_ = false;

    // Last: joined first on destruction, after the server has been stopped.
    std::jthread thread_;
};

// An HTTP server on a random loopback port whose routes the test defines. The routes get the
// server's own origin ("http://127.0.0.1:<port>"), so documents can name it.
class FakeServer {
public:
    using Routes = std::function<void(httplib::Server& server, const std::string& origin)>;

    explicit FakeServer(const Routes& routes);
    ~FakeServer();

    FakeServer(const FakeServer&) = delete;
    FakeServer& operator=(const FakeServer&) = delete;
    FakeServer(FakeServer&&) = delete;
    FakeServer& operator=(FakeServer&&) = delete;

    [[nodiscard]] const std::string& origin() const noexcept
    {
        return origin_;
    }

private:
    httplib::Server server_;
    std::string origin_;

    // Last: joined first on destruction, after the server has been stopped.
    std::jthread thread_;
};

// Runs one request to completion on the client, failing the test if it takes over 5 seconds.
[[nodiscard]] core::net::HttpResult run(core::net::HttpClient& client, core::net::HttpRequest request);

} // namespace binguschat::test
