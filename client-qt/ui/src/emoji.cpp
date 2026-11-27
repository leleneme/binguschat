// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "emoji.hpp"

#include <QChar>
#include <QList>
#include <QString>

#include <algorithm>
#include <string>
#include <string_view>

namespace binguschat::ui::emoji {

namespace {

    constexpr char32_t VARIATION_SELECTOR = 0xFE0F;

    bool can_start_emoji(char32_t code_point)
    {
        if (code_point < 0x80) {
            return code_point == U'#' || code_point == U'*' || (code_point >= U'0' && code_point <= U'9');
        }

        return code_point == 0xA9 || code_point == 0xAE || code_point >= 0x203C;
    }

    bool starts_with(std::string_view text, std::string_view prefix)
    {
        return text.substr(0, prefix.size()) == prefix;
    }

    void append_utf8(std::string& out, char32_t code_point)
    {
        if (code_point < 0x80) {
            out += static_cast<char>(code_point);
        } else if (code_point < 0x800) {
            out += static_cast<char>(0xC0 | (code_point >> 6));
            out += static_cast<char>(0x80 | (code_point & 0x3F));
        } else if (code_point < 0x10000) {
            out += static_cast<char>(0xE0 | (code_point >> 12));
            out += static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code_point & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code_point >> 18));
            out += static_cast<char>(0x80 | ((code_point >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code_point & 0x3F));
        }
    }

    std::size_t utf8_length(char first)
    {
        auto byte = static_cast<unsigned char>(first);
        return byte < 0x80 ? 1 : byte < 0xE0 ? 2 : byte < 0xF0 ? 3 : 4;
    }

    // Emoji that are also text symbols (©, ❤) are drawn as emoji only with a variation selector.
    bool needs_selector(const Emoji& emoji)
    {
        return emoji.sequence.ends_with("\xEF\xB8\x8F") && utf8_length(emoji.sequence.front()) + 3 == emoji.sequence.size();
    }

} // namespace

std::optional<Match> match_at(QStringView text, qsizetype position)
{
    std::string key;
    std::optional<Match> best;
    bool selector = false;

    qsizetype i = position;

    while (i < text.size()) {
        char32_t code_point = text[i].unicode();
        qsizetype width = 1;

        if (QChar::isHighSurrogate(code_point) && i + 1 < text.size() && text[i + 1].isLowSurrogate()) {
            code_point = QChar::surrogateToUcs4(text[i], text[i + 1]);
            width = 2;
        }

        if (i == position && !can_start_emoji(code_point)) {
            break;
        }

        if (code_point == VARIATION_SELECTOR) {
            if (best && best->start + best->length == i) {
                best->length += 1;
                selector = true;
            }

            i += 1;
            continue;
        }

        append_utf8(key, code_point);

        auto entry = std::ranges::lower_bound(KEYS, key, {}, &KeyEntry::key);

        if (entry == KEYS.end() || !starts_with(entry->key, key)) {
            break;
        }

        i += width;

        if (entry->key == key) {
            best = Match { .start = position, .length = i - position, .emoji = &EMOJI[entry->emoji] };
            selector = false;
        }
    }

    if (best && !selector && needs_selector(*best->emoji)) {
        return std::nullopt;
    }

    return best;
}

std::vector<Match> find_all(QStringView text)
{
    std::vector<Match> matches;

    for (qsizetype i = 0; i < text.size();) {
        if (std::optional<Match> match = match_at(text, i)) {
            i += match->length;
            matches.push_back(*match);
        } else {
            ++i;
        }
    }

    return matches;
}

int count_if_only_emoji(QStringView text)
{
    int count = 0;

    for (qsizetype i = 0; i < text.size();) {
        if (text[i].isSpace()) {
            ++i;
        } else if (std::optional<Match> match = match_at(text, i)) {
            i += match->length;
            ++count;
        } else {
            return 0;
        }
    }

    return count;
}

const Emoji* find_shortcode(QStringView name)
{
    std::string utf8 = QString { name }.toStdString();
    auto entry = std::ranges::lower_bound(SHORTCODE_NAMES, std::string_view { utf8 }, {}, &ShortcodeEntry::shortcode);

    if (entry == SHORTCODE_NAMES.end() || entry->shortcode != utf8) {
        return nullptr;
    }

    return &EMOJI[entry->emoji];
}

std::span<const ShortcodeEntry> shortcodes_starting_with(QStringView prefix)
{
    std::string utf8 = QString { prefix }.toStdString();

    auto first = std::ranges::lower_bound(SHORTCODE_NAMES, std::string_view { utf8 }, {}, &ShortcodeEntry::shortcode);
    auto last = std::find_if_not(first, SHORTCODE_NAMES.end(), [&](const ShortcodeEntry& entry) { return starts_with(entry.shortcode, utf8); });

    return { first, last };
}

std::span<const std::string_view> shortcodes(const Emoji& emoji)
{
    return std::span { SHORTCODES }.subspan(emoji.first_shortcode, emoji.shortcode_count);
}

const Emoji& with_skin_tone(const Emoji& base, int tone)
{
    if (tone < 1 || tone > 5) {
        return base;
    }

    const Emoji* variants = &base + 1;
    char32_t modifier = 0x1F3FA + static_cast<char32_t>(tone);

    for (int i = 0; i < base.variants; ++i) {
        bool tones = false;
        bool same = true;

        for (char32_t code_point : text(variants[i]).toUcs4()) {
            if (code_point >= 0x1F3FB && code_point <= 0x1F3FF) {
                tones = true;
                same = same && code_point == modifier;
            }
        }

        if (tones && same) {
            return variants[i];
        }
    }

    return base;
}

QString text(const Emoji& emoji)
{
    return QString::fromUtf8(emoji.sequence.data(), static_cast<qsizetype>(emoji.sequence.size()));
}

} // namespace binguschat::ui::emoji
