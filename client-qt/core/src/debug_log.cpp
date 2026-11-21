// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "debug_log.hpp"

#include <glaze/glaze.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>

namespace binguschat::core::detail {

namespace {

    // Commands remembered for pairing events with them; an answer comes long before this many more.
    constexpr std::size_t MAX_REMEMBERED_COMMANDS = 1000;

    // Secrets, and the avatar image a SetAvatar command carries (megabytes of escaped bytes).
    constexpr std::array SECRET_MEMBERS = { std::string_view { "password" }, std::string_view { "current_password" },
        std::string_view { "new_password" }, std::string_view { "recovery_code" }, std::string_view { "token" }, std::string_view { "proof" },
        std::string_view { "image" } };

    constexpr std::string_view REDACTED = "\"<redacted>\"";

    // The index just past the string starting at `start` (a quote), or npos if it never ends.
    std::size_t string_end(std::string_view text, std::size_t start)
    {
        for (std::size_t i = start + 1; i < text.size(); ++i) {
            if (text[i] == '\\') {
                ++i;
            } else if (text[i] == '"') {
                return i + 1;
            }
        }

        return std::string_view::npos;
    }

    std::size_t skip_space(std::string_view text, std::size_t i)
    {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r')) {
            ++i;
        }

        return i;
    }

    void cut(std::string& raw)
    {
        if (raw.size() > DEBUG_MAX_RAW_BYTES) {
            std::size_t total = raw.size();
            raw.resize(DEBUG_MAX_RAW_BYTES);
            raw += std::format("\n… ({} bytes in all)", total);
        }
    }

} // namespace

bool DebugLog::recording() const noexcept
{
    return recording_.load(std::memory_order_relaxed);
}

void DebugLog::set_recording(bool recording)
{
    recording_.store(recording, std::memory_order_relaxed);

    if (recording) {
        return;
    }

    std::scoped_lock lock { mutex_ };
    entries_.clear();
    entries_.shrink_to_fit();
    commands_.clear();
    command_order_.clear();
}

std::uint64_t DebugLog::add(DebugEntry entry)
{
    if (!recording()) {
        return 0;
    }

    entry.at = std::chrono::time_point_cast<std::chrono::milliseconds>(std::chrono::system_clock::now());
    cut(entry.raw);

    std::scoped_lock lock { mutex_ };
    entry.id = next_id_++;
    std::uint64_t id = entry.id;
    entries_.push_back(std::move(entry));

    if (entries_.size() > DEBUG_MAX_ENTRIES) {
        entries_.pop_front();
    }

    return id;
}

std::vector<DebugEntry> DebugLog::after(std::uint64_t id) const
{
    std::scoped_lock lock { mutex_ };

    // IDs increase along the deque.
    auto first = std::ranges::upper_bound(entries_, id, { }, &DebugEntry::id);
    return { first, entries_.end() };
}

void DebugLog::command_sent(std::uint64_t request, std::uint64_t entry)
{
    std::scoped_lock lock { mutex_ };
    commands_[request] = entry;
    command_order_.push_back(request);

    if (command_order_.size() > MAX_REMEMBERED_COMMANDS) {
        commands_.erase(command_order_.front());
        command_order_.pop_front();
    }
}

std::optional<std::uint64_t> DebugLog::command_entry(std::uint64_t request) const
{
    std::scoped_lock lock { mutex_ };
    auto found = commands_.find(request);
    return found == commands_.end() ? std::nullopt : std::optional { found->second };
}

std::string redact_json(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;

    while (i < text.size()) {
        if (text[i] != '"') {
            out += text[i++];
            continue;
        }

        std::size_t end = string_end(text, i);

        if (end == std::string_view::npos) {
            out += text.substr(i);
            break;
        }

        std::string_view name = text.substr(i + 1, end - i - 2);
        std::size_t colon = skip_space(text, end);

        // A secret member whose value is a string: keep everything up to the value, replace the value.
        if (colon < text.size() && text[colon] == ':' && std::ranges::contains(SECRET_MEMBERS, name)) {
            std::size_t value = skip_space(text, colon + 1);

            if (value < text.size() && text[value] == '"') {
                std::size_t value_end = string_end(text, value);

                if (value_end != std::string_view::npos) {
                    out += text.substr(i, value - i);
                    out += REDACTED;
                    i = value_end;
                    continue;
                }
            }
        }

        out += text.substr(i, end - i);
        i = end;
    }

    return out;
}

std::string debug_json(std::string_view text)
{
    std::string redacted = redact_json(text);

    if (redacted.empty() || glz::validate_json(redacted)) {
        return redacted;
    }

    return glz::prettify_json(redacted);
}

std::string short_type_name(std::string_view name)
{
    auto colons = name.rfind("::");
    return std::string { colons == std::string_view::npos ? name : name.substr(colons + 2) };
}

} // namespace binguschat::core::detail
