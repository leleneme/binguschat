// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_file.hpp"

namespace binguschat::ui {

bool starts_like_video(QByteArrayView start)
{
    if (start.size() < VIDEO_START_BYTES) {
        return false;
    }

    // The first box is short, so its length starts with a zero, which no text file does.
    if (start[0] == '\0' && start.sliced(4, 4) == "ftyp") {
        return true;
    }

    return start.startsWith("\x1a\x45\xdf\xa3") && (start.contains("webm") || start.contains("matroska"));
}

} // namespace binguschat::ui
