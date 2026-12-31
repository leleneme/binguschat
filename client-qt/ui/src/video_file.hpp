// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QByteArrayView>

namespace binguschat::ui {

inline constexpr qint64 VIDEO_START_BYTES = 64;

// Whether a file with these first VIDEO_START_BYTES is an MP4, QuickTime, WebM or Matroska one. The
// player also opens playlists, which would have it connect to any address they name.
[[nodiscard]] bool starts_like_video(QByteArrayView start);

} // namespace binguschat::ui
