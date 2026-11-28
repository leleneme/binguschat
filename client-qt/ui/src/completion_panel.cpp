// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "completion_panel.hpp"

#include "avatar.hpp"
#include "emoji_data.hpp"
#include "emoji_image.hpp"
#include "style.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QStyleOption>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int ROW_HEIGHT = 40;
    constexpr int CAPTION_HEIGHT = 28;
    constexpr int PADDING = 10;
    constexpr int PICTURE = 28;
    constexpr int GAP = 10;
    constexpr int MARGIN = 4;

    QColor muted(const QPalette& palette, bool current)
    {
        if (!current) {
            return palette.color(QPalette::PlaceholderText);
        }

        QColor color = palette.color(QPalette::HighlightedText);
        color.setAlphaF(0.75);
        return color;
    }

} // namespace

CompletionPanel::CompletionPanel(QWidget* parent)
    : QFrame { parent }
{
    setObjectName("completion_panel");
    setAttribute(Qt::WA_StyledBackground);
    setAttribute(Qt::WA_MouseTracking);
    setFocusPolicy(Qt::NoFocus);
    hide();
}

void CompletionPanel::set_avatars(AvatarStore* avatars)
{
    avatars_ = avatars;

    if (avatars_ != nullptr) {
        connect(avatars_, &AvatarStore::changed, this, qOverload<>(&QWidget::update));
    }
}

void CompletionPanel::set_self_avatar(const QString& file)
{
    self_avatar_ = file;
    update();
}

void CompletionPanel::set_completions(const QString& caption, std::vector<Completion> entries)
{
    caption_ = caption;
    entries_ = std::move(entries);
    current_ = entries_.empty() ? -1 : 0;

    resize(width(), sizeHint().height());
    update();
}

void CompletionPanel::move_current(int delta)
{
    if (entries_.empty()) {
        return;
    }

    int count = row_count();
    current_ = ((current_ + delta) % count + count) % count;
    update();
}

const Completion* CompletionPanel::current_completion() const
{
    return current_ >= 0 && current_ < row_count() ? &entries_[static_cast<size_t>(current_)] : nullptr;
}

int CompletionPanel::row_count() const noexcept
{
    return std::min(static_cast<int>(entries_.size()), MAX_ROWS);
}

QSize CompletionPanel::sizeHint() const
{
    return { 320, 2 * MARGIN + CAPTION_HEIGHT + row_count() * ROW_HEIGHT };
}

QRect CompletionPanel::row_rect(int row) const
{
    return { MARGIN, MARGIN + CAPTION_HEIGHT + row * ROW_HEIGHT, width() - 2 * MARGIN, ROW_HEIGHT };
}

int CompletionPanel::row_at(const QPoint& position) const
{
    for (int row = 0; row < row_count(); ++row) {
        if (row_rect(row).contains(position)) {
            return row;
        }
    }

    return -1;
}

void CompletionPanel::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter { this };

    QStyleOption option;
    option.initFrom(this);
    style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, this);

    painter.setRenderHint(QPainter::TextAntialiasing);

    QFont caption_font = bold_font(font());
    caption_font.setPointSizeF(font().pointSizeF() * 0.9);
    painter.setFont(caption_font);
    painter.setPen(palette().color(QPalette::PlaceholderText));

    QRect caption { MARGIN + PADDING, MARGIN, width() - 2 * (MARGIN + PADDING), CAPTION_HEIGHT };
    QFontMetricsF caption_metrics { caption_font };
    QString text = emoji::elided_text(caption_metrics, caption_, caption.width());
    qreal baseline = caption.center().y() + (caption_metrics.ascent() - caption_metrics.descent()) / 2;
    emoji::draw_text(painter, { static_cast<qreal>(caption.left()), baseline }, text);

    painter.setFont(font());

    for (int row = 0; row < row_count(); ++row) {
        paint_row(painter, entries_[static_cast<size_t>(row)], row_rect(row), row == current_);
    }
}

void CompletionPanel::paint_row(QPainter& painter, const Completion& entry, const QRect& rect, bool current)
{
    if (current) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::Highlight));
        painter.drawRoundedRect(QRectF { rect }, 4, 4);
        painter.restore();
    }

    QFontMetricsF metrics { font() };
    QColor text_color = palette().color(current ? QPalette::HighlightedText : QPalette::Text);
    qreal left = rect.left() + PADDING;
    qreal right = rect.right() + 1 - PADDING;

    if (entry.emoji != nullptr) {
        qreal side = std::round(PICTURE * 0.8);
        emoji::draw(painter, *entry.emoji, QRectF { left, rect.center().y() - side / 2.0 + 0.5, side, side });
        left += PICTURE + GAP - 4;
    } else {
        QString file = entry.self && !self_avatar_.isEmpty() ? self_avatar_
            : avatars_ != nullptr                           ? avatars_->file(entry.issuer, entry.avatar)
                                                            : QString { };
        QRectF picture { left, rect.center().y() - PICTURE / 2.0 + 0.5, static_cast<qreal>(PICTURE), static_cast<qreal>(PICTURE) };

        paint_avatar(painter, picture, avatar_pixmap(file, PICTURE, painter.device()->devicePixelRatioF()), entry.label, entry.key);
        left += PICTURE + GAP;
    }

    qreal baseline = rect.center().y() + (metrics.ascent() - metrics.descent()) / 2.0;
    qreal detail_width = std::min(emoji::text_width(metrics, entry.detail), (right - left) * 0.4);
    qreal label_width = right - left - (detail_width > 0 ? detail_width + GAP : 0);

    painter.setPen(text_color);
    emoji::draw_text(painter, { left, baseline }, emoji::elided_text(metrics, entry.label, label_width));

    if (detail_width > 0) {
        QString detail = emoji::elided_text(metrics, entry.detail, detail_width);

        painter.setPen(muted(palette(), current));
        emoji::draw_text(painter, { right - emoji::text_width(metrics, detail), baseline }, detail);
    }
}

void CompletionPanel::mouseMoveEvent(QMouseEvent* event)
{
    if (int row = row_at(event->position().toPoint()); row >= 0 && row != current_) {
        current_ = row;
        update();
    }
}

void CompletionPanel::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }

    if (int row = row_at(event->position().toPoint()); row >= 0) {
        emit picked(entries_[static_cast<size_t>(row)]);
    }
}

} // namespace binguschat::ui
