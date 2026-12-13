// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "markdown.hpp"

#include <QFont>
#include <QPalette>
#include <QPoint>
#include <QRectF>
#include <QPixmap>
#include <QSet>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QPainter;
class QQuickPaintedItem;

namespace binguschat::ui {

class MessageText {
public:
    // What is under a point: a link to open, or a hidden spoiler to reveal.
    struct Hit {
        QString url;
        bool masked = false;
        int spoiler = -1;
    };

    // Something in the text that reacts to a click, and where it starts, for the keyboard.
    struct Target {
        Hit hit;
        QRectF rect;
    };

    // A stretch of the message's text, in characters; blocks are one apart.
    struct Range {
        int from = 0;
        int to = 0;
    };

    // The picture of a custom emoji (its ID) `size` pixels wide at a device pixel ratio; null while it
    // is not on this device. An animated one is for the item showing it, in the `area` of it.
    using CustomImage = std::function<QPixmap(const QString& id, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area)>;

    // `revealed` holds the spoilers shown instead of hidden.
    MessageText(const markdown::Document& document, int width, const QFont& font, const QPalette& palette, const QSet<int>& revealed,
        CustomImage custom_image = { });
    ~MessageText();

    MessageText(const MessageText&) = delete;
    MessageText& operator=(const MessageText&) = delete;

    [[nodiscard]] int height() const noexcept;

    // Draws it with its top left at `origin`; text without a color of its own is drawn in `color`.
    // `selection` is drawn highlighted. `viewer` is the item it is drawn in, which is updated as
    // the animated emoji in it move.
    void paint(QPainter& painter, QPoint origin, const QColor& color, std::optional<Range> selection = std::nullopt,
        QQuickPaintedItem* viewer = nullptr) const;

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

    // The name, between colons, of the custom emoji under a point (relative to the top left); else empty.
    [[nodiscard]] QString emoji_name_at(QPoint point) const;

    // The links and hidden spoilers, in reading order; each one's rectangle is its first line's part.
    [[nodiscard]] std::vector<Target> targets() const;

private:
    struct Box;

    QPalette palette_;
    QSet<int> revealed_;
    CustomImage custom_image_;
    std::vector<std::unique_ptr<Box>> boxes_;
    std::vector<QRectF> bars_;
    int height_ = 0;
};

} // namespace binguschat::ui
