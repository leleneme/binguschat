// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "custom_emoji_object.hpp"

#include <QFontMetrics>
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

QTextCharFormat CustomEmojiObject::format(const QString& id, const QString& name, const QFont& font)
{
    QTextCharFormat format;
    format.setObjectType(TYPE);
    format.setFont(font);
    format.setVerticalAlignment(QTextCharFormat::AlignBaseline);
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

// Aligned to the baseline, the layout puts the format font's descent below it and the rest above:
// the line stays exactly as tall as the text's own.
QSizeF CustomEmojiObject::intrinsicSize(QTextDocument* document, int, const QTextFormat& format)
{
    QFont font = document->defaultFont();
    qreal descent = QFontMetrics { format.toCharFormat().font() }.descent();

    return { advance(font), QFontMetricsF { font }.ascent() + descent };
}

void CustomEmojiObject::drawObject(QPainter*, const QRectF&, QTextDocument*, int, const QTextFormat&)
{
}

} // namespace binguschat::ui
