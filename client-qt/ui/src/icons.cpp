// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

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

    constexpr int ICON_SIDE = 14;

    QByteArray colored_svg(const QString& name, const QColor& color)
    {
        QFile file { QStringLiteral(":/icons/%1.svg").arg(name) };

        if (!file.open(QIODevice::ReadOnly)) {
            return { };
        }

        QByteArray stroke = QStringLiteral(R"(stroke="%1" stroke-opacity="%2")").arg(color.name(QColor::HexRgb)).arg(static_cast<double>(color.alphaF())).toUtf8();
        return file.readAll().replace(R"(stroke="currentColor")", stroke);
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

IconButton::IconButton(const QString& icon, QWidget* parent)
    : QToolButton { parent }
    , icon_ { icon }
{
    setAutoRaise(true);
}

QSize IconButton::sizeHint() const
{
    return { 24, 22 };
}

void IconButton::set_icon(const QString& icon)
{
    icon_ = icon;
    update();
}

void IconButton::paintEvent(QPaintEvent* event)
{
    QToolButton::paintEvent(event);

    QColor color = palette().color(underMouse() || isChecked() ? QPalette::ButtonText : QPalette::PlaceholderText);

    if (isChecked()) {
        color = Qt::white;
    }

    if (!isEnabled()) {
        color.setAlphaF(color.alphaF() * 0.45F);
    }

    int side = std::min(ICON_SIDE, std::min(width(), height()) - 6);
    QPixmap pixmap = feather_pixmap(icon_, side, color, devicePixelRatioF());

    QRect area { 0, 0, side, side };
    area.moveCenter(rect().center());

    QPainter painter { this };
    painter.drawPixmap(area, pixmap);
}

} // namespace binguschat::ui
