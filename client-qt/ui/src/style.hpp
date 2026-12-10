// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "theme_colors.hpp"

#include <QColor>
#include <QFont>

class QGuiApplication;

namespace binguschat::ui {

enum class ThemeMode {
    SYSTEM,
    LIGHT,
    DARK,
};

void install_style(QGuiApplication& application);

// Does nothing before install_style.
void set_theme_mode(ThemeMode mode);

ThemeMode theme_mode() noexcept;

// The current theme's colors. The application's palette changes with them, and so does ThemeColors.
[[nodiscard]] const ThemeTokens& theme_tokens();

// Adwaita Mono, at the application's text size.
[[nodiscard]] QFont monospace_font();

// Works for fonts sized in points and in pixels.
[[nodiscard]] QFont scaled_font(QFont font, double factor);

// Semibold. Use this rather than QFont::setBold: Qt draws Adwaita Sans's named weights with the
// regular outlines, and thickens them itself from 700 up.
[[nodiscard]] QFont bold_font(QFont font);

} // namespace binguschat::ui
