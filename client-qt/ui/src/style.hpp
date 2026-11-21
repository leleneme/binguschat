// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

// The widget style, chosen here: Phantom (with our own palettes) or qlementine (with its light
// and dark themes). Change the define and rebuild; both are always linked.
#define BINGUSCHAT_STYLE_PHANTOM 1
#define BINGUSCHAT_STYLE_QLEMENTINE 2

#ifndef BINGUSCHAT_STYLE
// #define BINGUSCHAT_STYLE BINGUSCHAT_STYLE_PHANTOM
#define BINGUSCHAT_STYLE BINGUSCHAT_STYLE_QLEMENTINE
#endif

#include <QFont>

class QApplication;

namespace binguschat::ui {

enum class ThemeMode {
    SYSTEM,
    LIGHT,
    DARK,
};

// Replaces the platform style with the chosen one (BINGUSCHAT_STYLE) and its light and dark looks:
// Phantom with our own palettes, or qlementine with its themes. Starts in
// ThemeMode::SYSTEM, where the light or dark theme follows the system color scheme, including
// changes while the app runs.
void install_style(QApplication& application);

// Picks the theme explicitly, or returns to following the system. UI thread only; does nothing
// before install_style.
void set_theme_mode(ThemeMode mode);

ThemeMode theme_mode() noexcept;

// The font made larger or smaller by `factor`, whichever unit it is sized in: Phantom's fonts are in
// points, qlementine's in pixels (where pointSizeF is -1).
[[nodiscard]] QFont scaled_font(QFont font, double factor);

} // namespace binguschat::ui
