// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "net/http.hpp"

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace binguschat::core::net {

// One complete message, not interpreted.
struct SocketFrame {
    std::string text;
    bool binary = false;
};

// The connection is over; nothing follows. Exactly one of `code`, `refused` and `error` explains
// why: the server's close frame, the server's answer when it refused the upgrade, or a transport
// failure (TIMEOUT when nothing arrived for too long).
struct SocketClosed {
    std::optional<int> code;
    std::string reason;
    std::optional<HttpResponse> refused;
    std::optional<HttpError> error;
};

using SocketEvent = std::variant<SocketFrame, SocketClosed>;

// Receives what the socket reports, on the socket's thread. It must only hand the event off and
// never block. Returning false means it could not take the event now: the socket keeps it, reads
// nothing more and offers it again shortly.
using SocketSink = std::function<bool(SocketEvent& event)>;

struct WebSocketConfig {
    // ws:// (loopback only) or wss://.
    std::string url;
    std::string token;
    std::string user_agent = "Binguschat/0.1";

    // Larger messages end the connection.
    std::size_t max_message_bytes = 1024 * 1024;

    // The socket pings this often, and gives up when nothing at all arrived for `dead_after`.
    std::chrono::milliseconds ping_interval { 20'000 };
    std::chrono::milliseconds dead_after { 60'000 };
};

// One WebSocket on its own thread; messages are forwarded whole. TLS verification is always on
// and redirects are never followed. Our own pings make something arrive regularly even when the
// server is quiet, so a silent connection is a dead one.
//
// Destroying the socket sends what is still queued (best effort), closes the connection normally
// (1000) and joins its thread; the sink is not called after that.
class WebSocket {
public:
    WebSocket(std::string name, WebSocketConfig config, SocketSink sink);
    ~WebSocket();

    WebSocket(const WebSocket&) = delete;
    WebSocket& operator=(const WebSocket&) = delete;
    WebSocket(WebSocket&&) = delete;
    WebSocket& operator=(WebSocket&&) = delete;

    // A binary message. Thread-safe, never blocks; messages leave in order.
    void send(std::string message);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The event socket URL for a canonical guild origin: wss:// for https://, ws:// for loopback
// http:// (tests and local development), resuming after `after` when given.
[[nodiscard]] std::optional<std::string> event_socket_url(const std::string& origin, const std::optional<std::string>& after);

} // namespace binguschat::core::net
