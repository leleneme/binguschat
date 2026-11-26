// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/messages.hpp"
#include "binguschat/core/time.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace binguschat::core::detail {

// A queued message and when to try it next.
struct Outgoing {
    PendingMessage message;
    WallTime next_attempt { };
    bool in_flight = false;
};

// Messages written but not yet accepted by their guild, in the order they were written. Only one
// message per channel is up at a time, and failed ones do not hold the rest back.
class OutgoingQueue {
public:
    Outgoing& add(PendingMessage message, WallTime next_attempt);

    [[nodiscard]] Outgoing* find(std::string_view client_message_id);
    [[nodiscard]] bool contains(std::string_view client_message_id) const;

    std::optional<PendingMessage> remove(std::string_view client_message_id);

    [[nodiscard]] std::vector<PendingMessage> pending_in(const std::string& origin, const std::string& channel_id) const;

    // The IDs of the messages to start now.
    [[nodiscard]] std::vector<std::string> due(WallTime now) const;

    [[nodiscard]] std::optional<WallTime> next_deadline() const;

    void clear();

private:
    std::vector<Outgoing> messages_;
};

} // namespace binguschat::core::detail
