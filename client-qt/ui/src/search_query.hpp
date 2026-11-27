// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QString>
#include <QStringList>

#include <optional>

namespace binguschat::ui {

// What the search box says: words to find, and the filters written as from:, in:, has: and
// mentions:, resolved against the guild.
struct SearchQuery {
    QString text;
    QStringList author_ids;
    QStringList channel_ids;
    QStringList mentions;
    std::optional<core::SearchHas> has;

    // Set instead of the rest when a filter cannot be resolved: ready to show.
    QString error;

    [[nodiscard]] bool empty() const;
};

// `state` may be null, which leaves every name unknown.
[[nodiscard]] SearchQuery parse_search(const QString& input, const core::GuildState* state);

// The words a result should show highlighted: the text without OR, exclusions and quotes.
[[nodiscard]] QStringList search_terms(const QString& text);

} // namespace binguschat::ui
