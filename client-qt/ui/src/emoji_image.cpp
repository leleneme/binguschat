// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "emoji_image.hpp"
#include "emoji.hpp"

#include <QFile>
#include <QFontMetricsF>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPixmapCache>
#include <QString>
#include <QSvgRenderer>

#include <algorithm>
#include <cmath>

namespace binguschat::ui::emoji {

namespace {

    constexpr char32_t VARIATION_SELECTOR = 0xFE0F;
    constexpr char32_t ZERO_WIDTH_JOINER = 0x200D;

    // Twemoji names its files after the code points in hexadecimal, without the variation selectors
    // except inside joined sequences.
    QStringList file_names(const Emoji& emoji)
    {
        QStringList full;
        QStringList bare;
        bool joined = false;

        for (char32_t code_point : QString::fromUtf8(emoji.sequence.data(), static_cast<qsizetype>(emoji.sequence.size())).toUcs4()) {
            QString hex = QString::number(code_point, 16);

            full.push_back(hex);
            joined = joined || code_point == ZERO_WIDTH_JOINER;

            if (code_point != VARIATION_SELECTOR) {
                bare.push_back(hex);
            }
        }

        QStringList names { bare.join(u'-') };

        if (joined) {
            names.push_front(full.join(u'-'));
        }

        return names;
    }

    QString resource_path(const Emoji& emoji)
    {
        for (const QString& name : file_names(emoji)) {
            QString path = QStringLiteral(":/twemoji/%1.svg").arg(name);

            if (QFile::exists(path)) {
                return path;
            }
        }

        return {};
    }

    constexpr int GAP = 1;

    QImage render(const Emoji& emoji, int pixels)
    {
        QString path = resource_path(emoji);

        if (QSvgRenderer renderer { path }; renderer.isValid()) {
            QImage image { pixels, pixels, QImage::Format_ARGB32_Premultiplied };
            image.fill(Qt::transparent);

            QPainter painter { &image };
            renderer.render(&painter, QRectF { 0, 0, static_cast<qreal>(pixels), static_cast<qreal>(pixels) });

            return image;
        }

        return {};
    }

} // namespace

QPixmap image(const Emoji& emoji, int size, qreal ratio)
{
    int pixels = std::max(1, static_cast<int>(std::lround(size * ratio)));
    QString key = QStringLiteral("emoji/%1/%2").arg(&emoji - EMOJI.data()).arg(pixels);

    QPixmap pixmap;

    if (!QPixmapCache::find(key, &pixmap)) {
        pixmap = QPixmap::fromImage(render(emoji, pixels));
        pixmap.setDevicePixelRatio(ratio);
        QPixmapCache::insert(key, pixmap);
    }

    return pixmap;
}

void draw(QPainter& painter, const Emoji& emoji, const QRectF& target)
{
    qreal ratio = painter.device()->devicePixelRatioF();
    QPixmap pixmap = image(emoji, static_cast<int>(std::lround(target.width())), ratio);

    painter.drawPixmap(target.topLeft(), pixmap);
}

qreal text_width(const QFontMetricsF& metrics, const QString& text)
{
    qreal width = 0;
    qsizetype copied = 0;

    for (const Match& match : find_all(text)) {
        width += metrics.horizontalAdvance(text.mid(copied, match.start - copied)) + std::round(metrics.height()) + 2 * GAP;
        copied = match.start + match.length;
    }

    return width + metrics.horizontalAdvance(text.mid(copied));
}

QString elided_text(const QFontMetricsF& metrics, const QString& text, qreal width)
{
    if (text_width(metrics, text) <= width) {
        return text;
    }

    QString ellipsis = QStringLiteral("…");
    qreal room = width - metrics.horizontalAdvance(ellipsis);

    std::vector<Match> matches = find_all(text);
    auto next = matches.begin();
    qsizetype end = 0;

    while (end < text.size()) {
        qsizetype step = 1;

        if (next != matches.end() && next->start == end) {
            step = next->length;
            ++next;
        } else if (text[end].isHighSurrogate() && end + 1 < text.size() && text[end + 1].isLowSurrogate()) {
            step = 2;
        }

        if (text_width(metrics, text.left(end + step)) > room) {
            break;
        }

        end += step;
    }

    return text.left(end) + ellipsis;
}

void draw_text(QPainter& painter, QPointF baseline, const QString& text)
{
    QFontMetricsF metrics { painter.font() };
    qreal size = std::round(metrics.height());
    qsizetype copied = 0;

    auto draw_piece = [&](const QString& piece) {
        painter.drawText(baseline, piece);
        baseline.rx() += metrics.horizontalAdvance(piece);
    };

    for (const Match& match : find_all(text)) {
        draw_piece(text.mid(copied, match.start - copied));
        draw(painter, *match.emoji, QRectF { baseline.x() + GAP, baseline.y() - metrics.ascent(), size, size });
        baseline.rx() += size + 2 * GAP;
        copied = match.start + match.length;
    }

    draw_piece(text.mid(copied));
}

void draw_text_centered(QPainter& painter, const QRectF& target, const QString& text)
{
    if (find_all(text).empty()) {
        painter.drawText(target, Qt::AlignCenter, text);
        return;
    }

    QFontMetricsF metrics { painter.font() };
    QPointF baseline { target.center().x() - text_width(metrics, text) / 2, target.center().y() - metrics.height() / 2 + metrics.ascent() };

    draw_text(painter, baseline, text);
}

QString with_images(const QString& html, int size)
{
    QString out;
    qsizetype copied = 0;

    for (const Match& match : find_all(html)) {
        out += QStringView { html }.sliced(copied, match.start - copied);
        out += QStringLiteral("<img src=\"%1\" width=\"%2\" height=\"%2\" align=\"middle\">").arg(resource_path(*match.emoji)).arg(size);
        copied = match.start + match.length;
    }

    return out + QStringView { html }.sliced(copied);
}

void set_label_text(QLabel* label, const QString& text)
{
    if (find_all(text).empty()) {
        label->setTextFormat(Qt::PlainText);
        label->setText(text);
        return;
    }

    QString html = text.toHtmlEscaped();
    html.replace(u'\n', QStringLiteral("<br>"));

    label->setTextFormat(Qt::RichText);
    label->setText(with_images(html, static_cast<int>(std::lround(QFontMetricsF { label->font() }.height()))));
}

} // namespace binguschat::ui::emoji
