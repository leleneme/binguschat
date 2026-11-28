// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "markdown.hpp"

#include <QFont>
#include <QPalette>
#include <QPoint>
#include <QSet>
#include <QString>

#include <memory>
#include <optional>
#include <vector>

class QPainter;

namespace binguschat::ui {

// A message's formatted text laid out within a width: measured, painted and hit-tested from the
// same geometry.
class MessageText {
public:
    // What is under a point: a link to open, or a hidden spoiler to reveal.
    struct Hit {
        QString url;
        bool masked = false;
        int spoiler = -1;
    };

    // A stretch of the message's text, in characters; blocks are one apart.
    struct Range {
        int from = 0;
        int to = 0;
    };

    // `revealed` holds the spoilers shown instead of hidden.
    MessageText(const markdown::Document& document, int width, const QFont& font, const QPalette& palette, const QSet<int>& revealed);
    ~MessageText();

    MessageText(const MessageText&) = delete;
    MessageText& operator=(const MessageText&) = delete;

    [[nodiscard]] int height() const noexcept;

    // Draws it with its top left at `origin`; text without a color of its own is drawn in `color`.
    // `selection` is drawn highlighted.
    void paint(QPainter& painter, QPoint origin, const QColor& color, std::optional<Range> selection = std::nullopt) const;

    // The number of characters a selection can cover.
    [[nodiscard]] int length() const noexcept;

    // The character boundary nearest `point` (relative to the top left); the character under it
    // with `on_character`. Points outside the text give its start or end.
    [[nodiscard]] int position_at(QPoint point, bool on_character = false) const;

    // The word and the block around `position`.
    [[nodiscard]] std::optional<Range> word_at(int position) const;
    [[nodiscard]] std::optional<Range> block_at(int position) const;

    // What reads as the text of `range`: emoji as characters, hidden spoilers left out.
    [[nodiscard]] QString text(Range range) const;

    // `point` is relative to the top left.
    [[nodiscard]] std::optional<Hit> hit(QPoint point) const;

private:
    struct Box;

    QPalette palette_;
    QSet<int> revealed_;
    std::vector<std::unique_ptr<Box>> boxes_;
    std::vector<QRectF> bars_;
    int height_ = 0;
};

} // namespace binguschat::ui
