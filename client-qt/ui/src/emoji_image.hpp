// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "emoji_data.hpp"

#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QString>

class QFontMetricsF;
class QLabel;
class QPainter;

namespace binguschat::ui::emoji {

// The Twemoji drawing of `emoji`, `size` pixels square on a device with pixel ratio `ratio`.
[[nodiscard]] QPixmap image(const Emoji& emoji, int size, qreal ratio);

// Draws it into `target`, sharp on the painter's device.
void draw(QPainter& painter, const Emoji& emoji, const QRectF& target);

// How wide `text` is when its emoji are drawn as Twemoji, one line high.
[[nodiscard]] qreal text_width(const QFontMetricsF& metrics, const QString& text);

// `text` cut short with "…" to fit `width`, counting its emoji as they are drawn. Never cuts through an
// emoji.
[[nodiscard]] QString elided_text(const QFontMetricsF& metrics, const QString& text, qreal width);

// Draws one line of `text` in the painter's font and pen, its baseline starting at `baseline`.
void draw_text(QPainter& painter, QPointF baseline, const QString& text);

// Draws one line of `text` centered in `target`, in the painter's font and pen.
void draw_text_centered(QPainter& painter, const QRectF& target, const QString& text);

// `html` (rich text, escaped) with every emoji turned into an inline Twemoji picture `size` pixels high.
[[nodiscard]] QString with_images(const QString& html, int size);

// Sets a label's text, which is plain text, with its emoji drawn as Twemoji.
void set_label_text(QLabel* label, const QString& text);

} // namespace binguschat::ui::emoji
