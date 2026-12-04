// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "image_preview.hpp"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMovie>
#include <QPixmapCache>
#include <QWidget>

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

PreviewAnimations::PreviewAnimations(QWidget* viewport, QObject* parent)
    : QObject { parent }
    , viewport_ { viewport }
{
    sweep_.setInterval(IDLE_MS);
    connect(&sweep_, &QTimer::timeout, this, [this] { sweep(); });
}

QPixmap PreviewAnimations::frame(const QString& path, QSize pixels, qreal ratio)
{
    if (path.isEmpty() || stills_.contains(path)) {
        return { };
    }

    QString key = QStringLiteral("%1:%2x%3").arg(path).arg(pixels.width()).arg(pixels.height());
    auto found = movies_.find(key);

    if (found == movies_.end()) {
        QImageReader reader { path };

        if (!reader.supportsAnimation() || reader.imageCount() == 1 || !reader.size().isValid()) {
            stills_.insert(path);
            return { };
        }

        auto* movie = new QMovie { path, { }, this };
        movie->setScaledSize(reader.size().scaled(pixels, Qt::KeepAspectRatio));
        connect(movie, &QMovie::frameChanged, viewport_, qOverload<>(&QWidget::update));
        movie->start();

        found = movies_.insert(key, Playing { movie, { } });

        if (!sweep_.isActive()) {
            sweep_.start();
        }
    }

    found->drawn.start();

    QPixmap frame = found->movie->currentPixmap();
    frame.setDevicePixelRatio(ratio);
    return frame;
}

void PreviewAnimations::sweep()
{
    for (auto it = movies_.begin(); it != movies_.end();) {
        if (it->drawn.elapsed() > IDLE_MS) {
            delete it->movie;
            it = movies_.erase(it);
        } else {
            ++it;
        }
    }

    if (movies_.isEmpty()) {
        sweep_.stop();
    }
}

} // namespace binguschat::ui
