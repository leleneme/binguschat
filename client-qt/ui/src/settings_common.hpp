// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QDateTime>
#include <QString>


namespace binguschat::ui {

// The ID server's limits (ID spec §2 and §11).
inline constexpr int MAX_DISPLAY_NAME = 64;
inline constexpr int MAX_BIO = 300;
inline constexpr qsizetype MAX_AVATAR_BYTES = 5 * 1024 * 1024;
inline constexpr int AVATAR_SIDE = 1024;
inline constexpr int MIN_PASSWORD = 8;

QString date_text(const QDateTime& time);

} // namespace binguschat::ui
