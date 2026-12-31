// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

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

namespace binguschat::ui {

// Pictures larger than this stay files to open, so a channel never downloads them unasked and a
// preview never decodes something huge.
constexpr qint64 MAX_PREVIEW_BYTES = 16 * 1024 * 1024;

// The size of a picture on this device that Qt can read and that is small enough to preview, or an
// invalid size. Reads only its header.
[[nodiscard]] QSize preview_image_size(const QString& path);

// Whether a file on this device is a video of a kind the guild recognizes, so an unsent one looks as it
// will once sent.
[[nodiscard]] bool is_video_file(const QString& path);

// The picture in a file fitted in `size`, decoded at that size and cached; null when it cannot be
// decoded.
[[nodiscard]] QPixmap preview_pixmap(const QString& path, QSize size, qreal ratio);

} // namespace binguschat::ui
