// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "emoji_shortcode.hpp"

#include "emoji.hpp"

namespace binguschat::ui::emoji {

namespace {

    constexpr qsizetype MIN_OPEN_NAME = 2;

    bool name_character(QChar c)
    {
        return c.isLetterOrNumber() || c == u'_' || c == u'+' || c == u'-';
    }

    bool word_character(QChar c)
    {
        return c.isLetterOrNumber() || c == u'_';
    }

} // namespace

bool in_code(QStringView text)
{
    bool fence = false;
    bool inline_code = false;

    for (qsizetype i = 0; i < text.size();) {
        if (text[i] == u'\n') {
            inline_code = false;
            ++i;
            continue;
        }

        if (text[i] != u'`') {
            ++i;
            continue;
        }

        qsizetype run = 0;

        while (i + run < text.size() && text[i + run] == u'`') {
            ++run;
        }

        if (run >= 3) {
            fence = !fence;
            inline_code = false;
        } else if (!fence) {
            inline_code = !inline_code;
        }

        i += run;
    }

    return fence || inline_code;
}

std::optional<Typed> typed_shortcode(QStringView before)
{
    bool closed = before.endsWith(u':');
    qsizetype end = closed ? before.size() - 1 : before.size();
    qsizetype begin = end;

    while (begin > 0 && name_character(before[begin - 1])) {
        --begin;
    }

    if (begin == 0 || before[begin - 1] != u':') {
        return std::nullopt;
    }

    qsizetype start = begin - 1;
    QString name = before.sliced(begin, end - begin).toString().toLower();

    if (name.isEmpty() || (!closed && name.size() < MIN_OPEN_NAME) || (closed && find_shortcode(name) == nullptr)) {
        return std::nullopt;
    }

    if (start > 0 && (word_character(before[start - 1]) || before[start - 1] == u':')) {
        return std::nullopt;
    }

    if (in_code(before.first(start))) {
        return std::nullopt;
    }

    qsizetype word = start;

    while (word > 0 && !before[word - 1].isSpace()) {
        --word;
    }

    if (before.sliced(word, start - word).contains(QStringView { u"://" })) {
        return std::nullopt;
    }

    return Typed { .start = start, .name = name, .closed = closed };
}

} // namespace binguschat::ui::emoji
