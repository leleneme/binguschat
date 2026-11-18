// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/timestamp.hpp"

#include <charconv>
#include <chrono>

namespace binguschat::core::net {

namespace {

    // Reads exactly `width` digits at `position`, advancing it.
    std::optional<int> digits(std::string_view text, std::size_t& position, std::size_t width)
    {
        if (position + width > text.size()) {
            return std::nullopt;
        }

        int value = 0;
        const char* begin = text.data() + position;
        auto [end, error] = std::from_chars(begin, begin + width, value);

        if (error != std::errc { } || end != begin + width) {
            return std::nullopt;
        }

        position += width;
        return value;
    }

    bool expect(std::string_view text, std::size_t& position, char wanted)
    {
        if (position >= text.size() || (text[position] != wanted && !(wanted == 'T' && text[position] == 't'))) {
            return false;
        }

        ++position;
        return true;
    }

} // namespace

std::optional<WallTime> parse_timestamp(std::string_view text)
{
    using namespace std::chrono;

    std::size_t at = 0;

    auto year = digits(text, at, 4);
    bool dash1 = expect(text, at, '-');
    auto month = digits(text, at, 2);
    bool dash2 = expect(text, at, '-');
    auto day = digits(text, at, 2);
    bool t = expect(text, at, 'T');
    auto hour = digits(text, at, 2);
    bool colon1 = expect(text, at, ':');
    auto minute = digits(text, at, 2);
    bool colon2 = expect(text, at, ':');
    auto second = digits(text, at, 2);

    if (!year || !dash1 || !month || !dash2 || !day || !t || !hour || !colon1 || !minute || !colon2 || !second) {
        return std::nullopt;
    }

    year_month_day date { std::chrono::year { *year }, std::chrono::month { static_cast<unsigned>(*month) },
        std::chrono::day { static_cast<unsigned>(*day) } };

    if (!date.ok() || *hour > 23 || *minute > 59 || *second > 59) {
        return std::nullopt;
    }

    // Optional fraction: keep the first three digits, ignore the rest.
    milliseconds fraction { 0 };

    if (at < text.size() && text[at] == '.') {
        ++at;
        std::size_t start = at;
        int scale = 100;

        while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
            if (scale > 0) {
                fraction += milliseconds { (text[at] - '0') * scale };
                scale /= 10;
            }

            ++at;
        }

        if (at == start) {
            return std::nullopt;
        }
    }

    // Offset: Z, or +HH:MM / -HH:MM.
    minutes offset { 0 };

    if (at < text.size() && (text[at] == 'Z' || text[at] == 'z')) {
        ++at;
    } else if (at < text.size() && (text[at] == '+' || text[at] == '-')) {
        int sign = text[at] == '-' ? -1 : 1;
        ++at;

        auto offset_hours = digits(text, at, 2);
        bool colon = expect(text, at, ':');
        auto offset_minutes = digits(text, at, 2);

        if (!offset_hours || !colon || !offset_minutes || *offset_hours > 23 || *offset_minutes > 59) {
            return std::nullopt;
        }

        offset = minutes { sign * (*offset_hours * 60 + *offset_minutes) };
    } else {
        return std::nullopt;
    }

    if (at != text.size()) {
        return std::nullopt;
    }

    WallTime local = sys_days { date } + hours { *hour } + minutes { *minute } + seconds { *second } + fraction;
    return local - offset;
}

} // namespace binguschat::core::net
