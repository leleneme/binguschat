// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/time.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What the core sent and received, for a developer console (Config::debug_capture). Secrets are
// redacted before anything is recorded: passwords, tokens, identity proofs and Authorization headers.
namespace binguschat::core {

enum class DebugChannel {
    // HTTP exchanges and WebSocket traffic with the ID and guild servers.
    NETWORK,
    // Commands from the UI and the events it got back.
    CORE,
};

enum class DebugDirection {
    SENT,
    RECEIVED,
};

struct DebugField {
    std::string name;
    std::string value;
};

struct DebugEntry {
    // Increasing; never 0.
    std::uint64_t id = 0;

    // The system clock, even when Config::wall_clock replaces it.
    WallTime at;

    DebugChannel channel = DebugChannel::NETWORK;
    DebugDirection direction = DebugDirection::SENT;

    // "HTTP", "WebSocket", "Command", "Event" or "Cache".
    std::string kind;

    // One line for a list.
    std::string summary;

    // The entry this one answers: a response's request, an event's command.
    std::optional<std::uint64_t> answers;

    std::vector<DebugField> metadata;

    // Headers and body, or the JSON of a command or event; pretty-printed when it is JSON, cut
    // after DEBUG_MAX_RAW_BYTES.
    std::string raw;
};

inline constexpr std::size_t DEBUG_MAX_RAW_BYTES = 256 * 1024;

// The core keeps at most this many entries; older ones are dropped first.
inline constexpr std::size_t DEBUG_MAX_ENTRIES = 5000;

} // namespace binguschat::core
