// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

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

// One complete text message from the guild, not interpreted.
struct SocketFrame {
    std::string text;
};

// The connection is over; nothing follows. Exactly one of `code`, `refused` and `error` explains
// why: the guild's close frame, the guild's answer when it refused the upgrade, or a transport
// failure (TIMEOUT when nothing arrived for too long).
struct SocketClosed {
    std::optional<int> code;
    std::string reason;
    std::optional<HttpResponse> refused;
    std::optional<HttpError> error;
};

using SocketEvent = std::variant<SocketFrame, SocketClosed>;

// Receives what the socket reports, on the socket's thread. It must only hand the event off and
// never block for long. Returning false means it could not take the event now: a frame then ends
// the connection (it would otherwise be lost), and the closing report is offered again later.
using SocketSink = std::function<bool(SocketEvent& event)>;

struct GuildSocketConfig {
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

// One guild event WebSocket on its own thread (client spec §6, active guilds): an actor holding a
// curl multi handle with only this connection, sleeping in curl's poll. Messages are assembled and
// forwarded whole; their meaning is the coordinator's business.
//
// TLS verification is always on and redirects are never followed, as for HTTP. libcurl answers the
// guild's pings; the socket's own pings make sure something arrives regularly even when the guild
// is quiet, so a silent connection is a dead one.
//
// Destroying the socket closes the connection normally (1000) and joins its thread; the sink is
// not called after that.
class GuildSocket {
public:
    GuildSocket(std::string name, GuildSocketConfig config, SocketSink sink);
    ~GuildSocket();

    GuildSocket(const GuildSocket&) = delete;
    GuildSocket& operator=(const GuildSocket&) = delete;
    GuildSocket(GuildSocket&&) = delete;
    GuildSocket& operator=(GuildSocket&&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The event socket URL for a canonical guild origin: wss:// for https://, ws:// for loopback
// http:// (tests and local development), resuming after `after` when given.
[[nodiscard]] std::optional<std::string> event_socket_url(const std::string& origin, const std::optional<std::string>& after);

} // namespace binguschat::core::net
