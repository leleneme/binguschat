// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QSize>
#include <QString>
#include <QTimer>

class QMovie;
class QWidget;

namespace binguschat::ui {

// Pictures larger than this stay files to open, so a channel never downloads them unasked and a
// preview never decodes something huge.
constexpr qint64 MAX_PREVIEW_BYTES = 16 * 1024 * 1024;

// The size of a picture on this device that Qt can read and that is small enough to preview, or an
// invalid size. Reads only its header.
[[nodiscard]] QSize preview_image_size(const QString& path);

// The picture in a file fitted in `size`, decoded at that size and cached; null when it cannot be
// decoded.
[[nodiscard]] QPixmap preview_pixmap(const QString& path, QSize size, qreal ratio);

// Animated pictures play while they are drawn. One not drawn for a second (scrolled away, or the
// window hidden) stops, and starts over when it comes back.
class PreviewAnimations : public QObject {
public:
    // `viewport` is repainted on every frame.
    PreviewAnimations(QWidget* viewport, QObject* parent);

    // The current frame fitted in `pixels`, or a null pixmap when the file is not animated.
    [[nodiscard]] QPixmap frame(const QString& path, QSize pixels, qreal ratio);

private:
    static constexpr int IDLE_MS = 1000;

    struct Playing {
        QMovie* movie = nullptr;
        QElapsedTimer drawn;
    };

    void sweep();

    QWidget* viewport_;
    QHash<QString, Playing> movies_;
    QSet<QString> stills_;
    QTimer sweep_;
};

} // namespace binguschat::ui
