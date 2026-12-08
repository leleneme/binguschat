// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QColor>
#include <QFont>

class QApplication;

namespace binguschat::ui {

enum class ThemeMode {
    SYSTEM,
    LIGHT,
    DARK,
};

// The colors of a theme, which the style sheet names with @ (e.g. @text-2 for text_2).
struct ThemeTokens {
    QColor chrome_top;
    QColor chrome_bottom;
    QColor sidebar;
    QColor rail;
    QColor content;
    QColor raised;
    QColor line;
    QColor line_soft;
    QColor text;
    QColor text_2;
    QColor accent;
    QColor select_top;
    QColor select_bottom;
    QColor control_top;
    QColor control_bottom;
    QColor control_line;
    QColor hover;
    QColor tab_bottom;
    QColor tab_hover;
    QColor scroll;
    QColor error;
    QColor badge;
    QColor online;
    QColor offline;
    QColor caution;
};

void install_style(QApplication& application);

// Does nothing before install_style.
void set_theme_mode(ThemeMode mode);

ThemeMode theme_mode() noexcept;

// Text that reports a failure, in the current theme.
[[nodiscard]] QColor error_color();

// Speaking, connected: green.
[[nodiscard]] QColor online_color();
[[nodiscard]] QColor caution_color();

// The fill of unread and mention counts, which carry white text.
[[nodiscard]] QColor badge_color();

// The current theme's colors. The application's palette changes with them.
[[nodiscard]] const ThemeTokens& theme_tokens();
[[nodiscard]] bool dark_theme();

// Raised controls, such as the composer's buttons, in the current theme: a gradient from `top` to
// `bottom` inside `line`, which turns `hover_line` under the pointer.
struct ControlColors {
    QColor top;
    QColor bottom;
    QColor line;
    QColor hover_line;
    QColor accent;
};

[[nodiscard]] ControlColors control_colors();

// Adwaita Mono, at the application's text size.
[[nodiscard]] QFont monospace_font();

// Works for fonts sized in points and in pixels.
[[nodiscard]] QFont scaled_font(QFont font, double factor);

// Semibold. Use this rather than QFont::setBold: Qt draws Adwaita Sans's named weights with the
// regular outlines, and thickens them itself from 700 up.
[[nodiscard]] QFont bold_font(QFont font);

} // namespace binguschat::ui
