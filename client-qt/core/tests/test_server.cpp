// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "test_server.hpp"

#include <doctest/doctest.h>

#include <format>
#include <future>
#include <memory>

namespace binguschat::test {

using namespace std::chrono_literals;

TestServer::TestServer()
{
    server_.Get("/hello", [](const httplib::Request&, httplib::Response& response) {
        response.set_header("X-Test", "yes");
        response.set_content("hello", "text/plain");
    });

    server_.Post("/echo", [](const httplib::Request& request, httplib::Response& response) {
        response.set_header("X-Custom", request.get_header_value("X-Custom"));
        response.set_content(request.body, request.get_header_value("Content-Type"));
    });

    auto method = [](const httplib::Request& request, httplib::Response& response) {
        response.set_content(std::format("{}:{}", request.method, request.body), "text/plain");
    };

    server_.Put("/method", method);
    server_.Patch("/method", method);
    server_.Delete("/method", method);

    server_.Get("/big", [](const httplib::Request&, httplib::Response& response) {
        response.set_content(std::string(4096, 'x'), "text/plain");
    });

    server_.Get("/slow", [this](const httplib::Request&, httplib::Response& response) {
        std::unique_lock lock { mutex_ };
        released_.wait_for(lock, 5s, [this] { return releasing_; });
        response.set_content("late", "text/plain");
    });

    server_.Get("/api/thing", [](const httplib::Request&, httplib::Response& response) {
        response.set_content(R"({"id":"abc","count":3,"extra":true})", "application/json");
    });

    server_.Delete("/api/thing", [](const httplib::Request&, httplib::Response& response) {
        response.status = 204;
    });

    server_.Get("/api/error", [](const httplib::Request&, httplib::Response& response) {
        response.status = 403;
        response.set_header("Retry-After", "7");
        response.set_content(
            R"({"error":{"code":"forbidden","message":"No","details":[{"field":"name","code":"too_long","message":"Too long"}]}})",
            "application/json");
    });

    server_.Get("/api/html", [](const httplib::Request&, httplib::Response& response) {
        response.status = 502;
        response.set_content("<html>Bad Gateway</html>", "text/html");
    });

    port_ = server_.bind_to_any_port("127.0.0.1");
    REQUIRE(port_ > 0);

    thread_ = std::jthread { [this] { server_.listen_after_bind(); } };
    server_.wait_until_ready();
}

TestServer::~TestServer()
{
    {
        std::scoped_lock lock { mutex_ };
        releasing_ = true;
    }

    released_.notify_all();
    server_.stop();
}

std::string TestServer::url(std::string_view path) const
{
    return std::format("http://127.0.0.1:{}{}", port_, path);
}

FakeServer::FakeServer(const Routes& routes)
{
    int port = server_.bind_to_any_port("127.0.0.1");
    REQUIRE(port > 0);

    origin_ = std::format("http://127.0.0.1:{}", port);
    routes(server_, origin_);

    thread_ = std::jthread { [this] { server_.listen_after_bind(); } };
    server_.wait_until_ready();
}

FakeServer::~FakeServer()
{
    server_.stop();
}

core::net::HttpResult run(core::net::HttpClient& client, core::net::HttpRequest request)
{
    // Shared, so a completion arriving after a failed wait does not touch a dead promise.
    auto promise = std::make_shared<std::promise<core::net::HttpResult>>();
    auto future = promise->get_future();

    REQUIRE(client.start(std::move(request), [promise](core::net::HttpResult result) {
        promise->set_value(std::move(result));
    }));

    REQUIRE(future.wait_for(5s) == std::future_status::ready);
    return future.get();
}

} // namespace binguschat::test
