// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QIcon>
#include <QPixmap>

namespace binguschat::ui {

// One of the bundled Feather icons, by its Feather name, drawn in `color`.
[[nodiscard]] QPixmap feather_pixmap(const QString& name, int side, const QColor& color, qreal ratio);
[[nodiscard]] QIcon feather_icon(const QString& name, int side, const QColor& color, qreal ratio);

} // namespace binguschat::ui
