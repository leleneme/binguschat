// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

class QApplication;

namespace binguschat::ui {

enum class ThemeMode {
    SYSTEM,
    LIGHT,
    DARK,
};

// Replaces the platform style with Phantom and our own light and dark palettes. Starts in
// ThemeMode::SYSTEM, where the light or dark theme follows the system color scheme, including
// changes while the app runs.
void install_style(QApplication& application);

// Picks the theme explicitly, or returns to following the system. UI thread only; does nothing
// before install_style.
void set_theme_mode(ThemeMode mode);

ThemeMode theme_mode() noexcept;

} // namespace binguschat::ui
