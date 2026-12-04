// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/debug.hpp"

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace binguschat::core::detail {

// What the core sent and received, for Core::debug_entries. Thread-safe: the network thread, the
// coordinator and the UI thread all write to it.
class DebugLog {
public:
    // Stamps the entry with its ID and time, cuts its raw data, and returns the ID. While not
    // recording, drops it and returns 0.
    std::uint64_t add(DebugEntry entry);

    // Whether entries are kept now. Callers check it before building an entry, which costs (a
    // channel's whole message list as JSON, say).
    [[nodiscard]] bool recording() const noexcept;

    // Like a browser's console, the log keeps only what happens while it is looked at: stopping
    // forgets every entry. IDs keep counting up, so a reader's "after" stays valid.
    void set_recording(bool recording);

    // Entries with an ID above `id`, oldest first.
    [[nodiscard]] std::vector<DebugEntry> after(std::uint64_t id) const;

    // Which entry carried the command with this request ID, so events answering it can say so.
    void command_sent(std::uint64_t request, std::uint64_t entry);
    [[nodiscard]] std::optional<std::uint64_t> command_entry(std::uint64_t request) const;

private:
    std::atomic<bool> recording_ { false };
    mutable std::mutex mutex_;
    std::deque<DebugEntry> entries_;
    std::uint64_t next_id_ = 1;

    // Request ID to entry ID, for the most recent commands only.
    std::unordered_map<std::uint64_t, std::uint64_t> commands_;
    std::deque<std::uint64_t> command_order_;
};

// Replaces the string values of secret members ("password", "token", "proof") in JSON text, without
// otherwise changing it. Text that is not JSON passes through unchanged.
[[nodiscard]] std::string redact_json(std::string_view text);

// Redacted, then pretty-printed when it is JSON.
[[nodiscard]] std::string debug_json(std::string_view text);

// The type's name without its namespaces: "SignIn".
[[nodiscard]] std::string short_type_name(std::string_view name);

} // namespace binguschat::core::detail
