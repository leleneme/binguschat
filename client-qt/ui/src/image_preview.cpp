// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "image_preview.hpp"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeDatabase>
#include <QMovie>
#include <QPixmapCache>

#include <algorithm>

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

bool is_video_file(const QString& path)
{
    static const QStringList kinds { QStringLiteral("video/mp4"), QStringLiteral("video/quicktime"), QStringLiteral("video/webm"),
        QStringLiteral("video/x-matroska"), QStringLiteral("video/x-msvideo") };

    QMimeType type = QMimeDatabase { }.mimeTypeForFile(path);

    // Some audio types inherit from the video type of their container.
    return type.name().startsWith(QLatin1String("video/")) && std::ranges::any_of(kinds, [&](const QString& kind) { return type.inherits(kind); });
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
