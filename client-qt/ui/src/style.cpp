// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "style.hpp"

#include <QApplication>
#include <QFontDatabase>
#include <QStyleFactory>
#include <QStyleHints>

#include <algorithm>
#include <array>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int FONT_PIXELS = 14;

    const QString SANS_FAMILY = QStringLiteral("Adwaita Sans");
    const QString MONO_FAMILY = QStringLiteral("Adwaita Mono");

    constexpr std::array FONT_FILES = {
        ":/fonts/sans/AdwaitaSans-Regular.ttf",
        ":/fonts/sans/AdwaitaSans-Italic.ttf",
        ":/fonts/mono/AdwaitaMono-Regular.ttf",
        ":/fonts/mono/AdwaitaMono-Italic.ttf",
        ":/fonts/mono/AdwaitaMono-Bold.ttf",
        ":/fonts/mono/AdwaitaMono-BoldItalic.ttf",
    };

    bool installed = false;
    ThemeMode current_mode = ThemeMode::SYSTEM;

    void apply_theme()
    {
        if (!installed) {
            return;
        }

        switch (current_mode) {
        case ThemeMode::LIGHT:
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
            break;
        case ThemeMode::DARK:
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
            break;
        case ThemeMode::SYSTEM:
            QGuiApplication::styleHints()->unsetColorScheme();
            break;
        }
    }

} // namespace

void install_style(QApplication&)
{
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    for (const char* file : FONT_FILES) {
        QFontDatabase::addApplicationFont(QString::fromLatin1(file));
    }

    QFont font { SANS_FAMILY };
    font.setPixelSize(FONT_PIXELS);
    QApplication::setFont(font);

    installed = true;
    current_mode = ThemeMode::SYSTEM;
    apply_theme();
}

void set_theme_mode(ThemeMode mode)
{
    current_mode = mode;
    apply_theme();
}

ThemeMode theme_mode() noexcept
{
    return current_mode;
}

QFont monospace_font()
{
    QFont font { MONO_FAMILY };
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(FONT_PIXELS);
    return font;
}

QFont scaled_font(QFont font, double factor)
{
    if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * factor);
    } else if (font.pixelSize() > 0) {
        font.setPixelSize(std::max(1, static_cast<int>(std::lround(font.pixelSize() * factor))));
    }

    return font;
}

} // namespace binguschat::ui
