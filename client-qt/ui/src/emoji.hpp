// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "emoji_data.hpp"

#include <QString>
#include <QStringView>

#include <optional>
#include <span>
#include <vector>

namespace binguschat::ui::emoji {

// An emoji in a text: where it is, and the table entry it is.
struct Match {
    qsizetype start = 0;
    qsizetype length = 0;
    const Emoji* emoji = nullptr;
};

// The longest emoji starting at `position`. Variation selectors may be left out, except after
// emoji that are also text symbols, such as ©.
[[nodiscard]] std::optional<Match> match_at(QStringView text, qsizetype position);

[[nodiscard]] std::vector<Match> find_all(QStringView text);

// How many emoji `text` is made of, when it holds nothing but emoji and whitespace; otherwise 0.
[[nodiscard]] int count_if_only_emoji(QStringView text);

// `name` is a shortcode without its colons.
[[nodiscard]] const Emoji* find_shortcode(QStringView name);

// The shortcodes starting with `prefix`, in alphabetical order.
[[nodiscard]] std::span<const ShortcodeEntry> shortcodes_starting_with(QStringView prefix);

[[nodiscard]] std::span<const std::string_view> shortcodes(const Emoji& emoji);

// The emoji that follows `base` in the table with every person in it in `tone` (1 light to 5 dark);
// `base` itself for tone 0, or when it has no such variant.
[[nodiscard]] const Emoji& with_skin_tone(const Emoji& base, int tone);

// The characters of `emoji`, to insert into a text.
[[nodiscard]] QString text(const Emoji& emoji);

} // namespace binguschat::ui::emoji
