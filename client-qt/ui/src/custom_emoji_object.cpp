// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "custom_emoji_object.hpp"

#include <QFontMetricsF>
#include <QTextDocument>

#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int GAP = 1;

} // namespace

CustomEmojiObject::CustomEmojiObject(QObject* parent)
    : QObject { parent }
{
}

QTextCharFormat CustomEmojiObject::format(const QString& id, const QString& name)
{
    QTextCharFormat format;
    format.setObjectType(TYPE);
    format.setProperty(ID, id);
    format.setProperty(NAME, name);
    return format;
}

QString CustomEmojiObject::id_of(const QTextCharFormat& format)
{
    return format.objectType() == TYPE ? format.stringProperty(ID) : QString { };
}

int CustomEmojiObject::picture_size(const QFont& font)
{
    return static_cast<int>(std::floor(QFontMetricsF { font }.height()));
}

qreal CustomEmojiObject::advance(const QFont& font)
{
    return picture_size(font) + 2 * GAP;
}

QSizeF CustomEmojiObject::intrinsicSize(QTextDocument* document, int, const QTextFormat&)
{
    QFont font = document->defaultFont();

    // The layout puts all but a pixel of the height above the baseline: this keeps the line as tall as
    // the text's own.
    return { advance(font), std::floor(QFontMetricsF { font }.ascent()) + 1 };
}

void CustomEmojiObject::drawObject(QPainter*, const QRectF&, QTextDocument*, int, const QTextFormat&)
{
}

} // namespace binguschat::ui
