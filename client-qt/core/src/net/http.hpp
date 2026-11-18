// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace binguschat::core::net {

inline constexpr std::chrono::milliseconds DEFAULT_HTTP_TIMEOUT { 30'000 };
inline constexpr std::size_t DEFAULT_MAX_RESPONSE_BYTES = 8 * 1024 * 1024;

enum class HttpMethod {
    GET,
    HEAD,
    POST,
    PUT,
    PATCH,
    // The trailing underscore avoids the DELETE macro from <winnt.h>.
    DELETE_,
};

struct HttpHeader {
    std::string name;
    std::string value;
};

struct HttpRequest {
    HttpMethod method = HttpMethod::GET;

    // https:// for any host; plain http:// only for loopback hosts (local development).
    std::string url;

    std::vector<HttpHeader> headers;
    std::string body;

    // For the whole exchange, connecting included.
    std::chrono::milliseconds timeout = DEFAULT_HTTP_TIMEOUT;

    // Larger response bodies fail with TOO_LARGE instead of being buffered.
    std::size_t max_response_bytes = DEFAULT_MAX_RESPONSE_BYTES;
};

// Any status counts as a response; deciding what a 404 means is the caller's job.
struct HttpResponse {
    int status = 0;
    std::vector<HttpHeader> headers;
    std::string body;

    // The first header with this name, compared case-insensitively.
    [[nodiscard]] std::optional<std::string_view> header(std::string_view name) const;
};

enum class HttpErrorKind {
    // Rejected before sending: malformed URL, unsupported scheme, bad header, bad limits.
    INVALID_REQUEST,
    // Plain http:// to a host that is not loopback.
    INSECURE_URL,
    RESOLVE,
    CONNECT,
    // Handshake failures and certificate or hostname verification failures.
    TLS,
    TIMEOUT,
    // The connection failed mid-exchange, or the server spoke broken HTTP.
    NETWORK,
    TOO_LARGE,
    CANCELLED,
    // The client stopped before the request finished.
    SHUTDOWN,
};

struct HttpError {
    HttpErrorKind kind = HttpErrorKind::NETWORK;
    std::string detail;
};

using HttpResult = std::expected<HttpResponse, HttpError>;

[[nodiscard]] std::string_view to_string(HttpErrorKind kind) noexcept;

} // namespace binguschat::core::net
