// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QPoint>
#include <QPointF>
#include <QString>

#include <functional>

class QImage;
class QQmlEngine;

namespace binguschat::ui {

// The QML engine every view shares. It serves icons as image://icon/<name>?color=<color>, and
// avatars and application icons at the URLs avatar_url and app_icon_url make.
[[nodiscard]] QQmlEngine& quick_engine();

// A point in a view's scene, on the screen.
using ToScreen = std::function<QPoint(QPointF)>;

// A member's avatar: the picture in `file` when there is one, else the initials of `name` on the
// color `key` picks, as paint_avatar draws them.
[[nodiscard]] QString avatar_url(const QString& file, const QString& name, const QString& key);

// Serves `image` to QML until released, as the URL returned.
[[nodiscard]] QString hold_image(const QImage& image);
void release_image(const QString& url);

// An application's icon by its name in the icon theme, or a generic one.
[[nodiscard]] QString app_icon_url(const QString& name);

} // namespace binguschat::ui
