// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "image_preview.hpp"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMovie>
#include <QPixmapCache>

namespace binguschat::ui {

QSize preview_image_size(const QString& path)
{
    if (QFileInfo info { path }; !info.isFile() || info.size() > MAX_PREVIEW_BYTES) {
        return { };
    }

    QImageReader reader { path };

    if (QSize size = reader.size(); reader.canRead() && size.isValid() && !size.isEmpty()) {
        return size;
    }

    return { };
}

QSize linked_image_size(const QString& path)
{
    constexpr qint64 MAX_PIXELS = 50'000'000;

    QImageReader reader { path };
    QByteArray format = reader.format();
    QSize size = reader.size();

    if ((format != "png" && format != "jpeg" && format != "gif" && format != "webp") || size.isEmpty()
        || qint64 { size.width() } * size.height() > MAX_PIXELS) {
        return { };
    }

    return reader.transformation().testFlag(QImageIOHandler::TransformationRotate90) ? size.transposed() : size;
}

QPixmap preview_pixmap(const QString& path, QSize size, qreal ratio)
{
    // Files that are there but cannot be decoded, so they are not read again on every paint.
    static QSet<QString> broken;

    if (path.isEmpty() || broken.contains(path)) {
        return { };
    }

    QString key = QStringLiteral("preview:%1:%2x%3:%4").arg(path).arg(size.width()).arg(size.height()).arg(ratio);
    QPixmap pixmap;

    if (QPixmapCache::find(key, &pixmap)) {
        return pixmap;
    }

    QSize pixels = (QSizeF { size } * ratio).toSize();
    QImageReader reader { path };
    reader.setAutoTransform(true);

    // Decoding at the shown size is much cheaper, but only when no rotation swaps the sides.
    if (QSize full = reader.size(); reader.transformation() == QImageIOHandler::TransformationNone && full.isValid()
        && (full.width() > pixels.width() || full.height() > pixels.height())) {
        reader.setScaledSize(full.scaled(pixels, Qt::KeepAspectRatio));
    }

    QImage image = reader.read();

    if (image.isNull()) {
        if (QFile::exists(path)) {
            broken.insert(path);
        }

        return { };
    }

    pixmap = QPixmap::fromImage(image.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    pixmap.setDevicePixelRatio(ratio);
    QPixmapCache::insert(key, pixmap);
    return pixmap;
}

} // namespace binguschat::ui
