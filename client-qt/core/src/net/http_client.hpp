// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "net/http.hpp"

#include "binguschat/core/queue.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <string>

namespace binguschat::core::detail {
class DebugLog;
} // namespace binguschat::core::detail

namespace binguschat::core::net {

struct HttpRequestId {
    std::uint64_t value = 0;

    friend auto operator<=>(const HttpRequestId&, const HttpRequestId&) = default;
};

// Receives the outcome of one request. Runs on the network thread, so it must only hand the result
// off (for example, send it to an actor's address) and never block.
using HttpCompletion = std::move_only_function<void(HttpResult)>;

struct HttpClientConfig {
    std::size_t inbox_capacity = 256;
    std::string user_agent = "BingusChat/0.1";

    // Records every request and its outcome, secrets redacted.
    std::shared_ptr<detail::DebugLog> debug = nullptr;
};

// Runs every HTTP exchange on one network thread, an actor sleeping in curl's poll.
//
// Certificate and hostname verification are always on, with TLS 1.2 as the minimum. Redirects are
// never followed, so credentials never travel to a host the caller did not name. Each started
// request's completion runs exactly once: with the response, an error, CANCELLED or SHUTDOWN.
class HttpClient {
public:
    explicit HttpClient(HttpClientConfig config = { });
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;
    HttpClient(HttpClient&&) = delete;
    HttpClient& operator=(HttpClient&&) = delete;

    // Callable from any thread. Fails with FULL or CLOSED when the network thread cannot take the
    // request; then nothing was started and done is never called.
    [[nodiscard]] std::expected<HttpRequestId, QueueError> start(HttpRequest request, HttpCompletion done);

    // Callable from any thread. If the request is still running, its completion gets CANCELLED.
    void cancel(HttpRequestId id);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace binguschat::core::net
