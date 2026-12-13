// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "animated_emoji.hpp"

#include "avatar.hpp"
#include "emoji_animator.hpp"

#include <QPainter>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

AnimatedEmoji::AnimatedEmoji(QQuickItem* parent)
    : QQuickPaintedItem { parent }
{
}

void AnimatedEmoji::set_source(const QString& source)
{
    if (source == source_) {
        return;
    }

    source_ = source;
    QUrl url { source };
    file_ = url.isLocalFile() ? url.toLocalFile() : source;

    update();
    emit source_changed();
}

void AnimatedEmoji::paint(QPainter* painter)
{
    EmojiAnimator::instance().begin_paint(this);

    int side = static_cast<int>(std::lround(std::min(width(), height())));

    if (file_.isEmpty() || side <= 0) {
        return;
    }

    QRectF area { (width() - side) / 2, (height() - side) / 2, static_cast<qreal>(side), static_cast<qreal>(side) };
    QPixmap picture = emoji_pixmap(file_, side, painter->device()->devicePixelRatioF(), this, area);

    painter->drawPixmap(area.topLeft(), picture);
}

} // namespace binguschat::ui
