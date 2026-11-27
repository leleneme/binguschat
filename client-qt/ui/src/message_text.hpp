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

    // `revealed` holds the spoilers shown instead of hidden.
    MessageText(const markdown::Document& document, int width, const QFont& font, const QPalette& palette, const QSet<int>& revealed);
    ~MessageText();

    MessageText(const MessageText&) = delete;
    MessageText& operator=(const MessageText&) = delete;

    [[nodiscard]] int height() const noexcept;

    // Draws it with its top left at `origin`; text without a color of its own is drawn in `color`.
    void paint(QPainter& painter, QPoint origin, const QColor& color) const;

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
