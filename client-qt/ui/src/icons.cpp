// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "icons.hpp"

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QPixmapCache>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    QByteArray colored_svg(const QString& name, const QColor& color)
    {
        QFile file { QStringLiteral(":/icons/%1.svg").arg(name) };

        if (!file.open(QIODevice::ReadOnly)) {
            return { };
        }

        QByteArray stroke = QStringLiteral(R"(stroke="%1" stroke-opacity="%2")").arg(color.name(QColor::HexRgb)).arg(static_cast<double>(color.alphaF())).toUtf8();
        QByteArray fill = QByteArray { stroke }.replace("stroke", "fill");
        return file.readAll().replace(R"(stroke="currentColor")", stroke).replace(R"(fill="currentColor")", fill);
    }

} // namespace

QPixmap feather_pixmap(const QString& name, int side, const QColor& color, qreal ratio)
{
    QString key = QStringLiteral("feather:%1:%2:%3:%4").arg(name, QString::number(side), QString::number(color.rgba()), QString::number(ratio));
    QPixmap pixmap;

    if (QPixmapCache::find(key, &pixmap)) {
        return pixmap;
    }

    QByteArray svg = colored_svg(name, color);
    QBuffer buffer { &svg };
    QImageReader reader { &buffer, "svg" };

    int pixels = static_cast<int>(std::lround(side * ratio));
    reader.setScaledSize({ pixels, pixels });

    pixmap = QPixmap::fromImage(reader.read());
    pixmap.setDevicePixelRatio(ratio);
    QPixmapCache::insert(key, pixmap);
    return pixmap;
}

QIcon feather_icon(const QString& name, int side, const QColor& color, qreal ratio)
{
    return QIcon { feather_pixmap(name, side, color, ratio) };
}

} // namespace binguschat::ui
