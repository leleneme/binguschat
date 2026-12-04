// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// Checks for identifiers that come from servers or the UI and end up in URLs, keys or storage.
namespace binguschat::core::detail {

// A lowercase UUID, as the guild writes them.
[[nodiscard]] inline bool is_uuid(std::string_view text) noexcept
{
    if (text.size() != 36) {
        return false;
    }

    for (std::size_t index = 0; index < text.size(); ++index) {
        char c = text[index];
        bool dash = index == 8 || index == 13 || index == 18 || index == 23;

        if (dash ? c != '-' : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }

    return true;
}

// An event cursor's number: decimal digits without leading zeros that fit in an int64.
[[nodiscard]] inline std::optional<std::int64_t> parse_cursor(std::string_view text) noexcept
{
    if (text.empty() || text.front() < '0' || text.front() > '9' || (text.size() > 1 && text.front() == '0')) {
        return std::nullopt;
    }

    std::int64_t value = 0;
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);

    if (error != std::errc { } || end != text.data() + text.size()) {
        return std::nullopt;
    }

    return value;
}

[[nodiscard]] inline bool is_cursor(std::string_view text) noexcept
{
    return parse_cursor(text).has_value();
}

// Whether cursor `a` comes after `b`. Both are valid cursors.
[[nodiscard]] inline bool cursor_after(std::string_view a, std::string_view b) noexcept
{
    return a.size() != b.size() ? a.size() > b.size() : a > b;
}

} // namespace binguschat::core::detail
