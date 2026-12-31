// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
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

    // Sent as the body instead of `body` (POST and PUT only), read while sending. A file that cannot be read
    // fails the request with INVALID_REQUEST before anything is sent.
    std::optional<std::filesystem::path> body_file;

    // A successful (2xx) body goes to this file instead of `HttpResponse::body`, via an owner-only
    // temporary file renamed into place once complete. Error bodies stay in memory. Parent
    // directories are created owner-only.
    std::optional<std::filesystem::path> response_file;

    // Part of the URL that the debug log must not show.
    std::string secret;

    // Fails when the host turns out to be this computer or on a private network, before the request is
    // sent. For URLs that other people chose.
    bool public_only = false;

    // For the whole exchange, connecting included.
    std::chrono::milliseconds timeout = DEFAULT_HTTP_TIMEOUT;

    // Larger response bodies fail with TOO_LARGE instead of being buffered.
    std::size_t max_response_bytes = DEFAULT_MAX_RESPONSE_BYTES;

    // When the client stops, the request still gets a short while to finish instead of SHUTDOWN.
    bool finish_on_shutdown = false;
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
