// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QString>

class QQmlEngine;

namespace binguschat::ui {

// The one QML engine every Qt Quick view in the application shares. It serves Feather icons as
// image://icon/<name>?color=<color> and avatars as the URL avatar_url makes.
[[nodiscard]] QQmlEngine& quick_engine();

// A member's avatar: the picture in `file` when there is one, else the initials of `name` on the
// color `key` picks, as paint_avatar draws them.
[[nodiscard]] QString avatar_url(const QString& file, const QString& name, const QString& key);

} // namespace binguschat::ui
