// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QString>
#include <QStringView>

#include <optional>

namespace binguschat::ui::emoji {

// A shortcode being typed, ending the text before the cursor.
struct Typed {
    // Where its opening colon is.
    qsizetype start = 0;

    // In lower case, without colons.
    QString name;

    // Whether the closing colon is typed too.
    bool closed = false;
};

// Whether the end of `text` is inside inline code or a code block that is still open.
[[nodiscard]] bool in_code(QStringView text);

// The shortcode that ends `before`, the text before the cursor: ":name" after the start of a text,
// a space or punctuation, with at least two characters, and ":name:" with any known name. Nothing
// inside code, or in a word that is a URL.
[[nodiscard]] std::optional<Typed> typed_shortcode(QStringView before);

} // namespace binguschat::ui::emoji
