// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "style.hpp"

#if BINGUSCHAT_STYLE == BINGUSCHAT_STYLE_QLEMENTINE
#include <oclero/qlementine/style/QlementineStyle.hpp>
#include <oclero/qlementine/style/Theme.hpp>
#elif BINGUSCHAT_STYLE == BINGUSCHAT_STYLE_PHANTOM
#include <phantomstyle.h>
#else
#error "BINGUSCHAT_STYLE must be BINGUSCHAT_STYLE_PHANTOM or BINGUSCHAT_STYLE_QLEMENTINE"
#endif

#include <QApplication>
#include <QPalette>
#include <QStyleHints>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

#if BINGUSCHAT_STYLE == BINGUSCHAT_STYLE_PHANTOM
    struct ThemeColors {
        QColor window;
        QColor button;
        QColor base;
        QColor alternate_base;
        QColor text;
        QColor disabled_text;
        QColor placeholder_text;
        QColor highlight;
        QColor highlighted_text;
        QColor link;
    };

    // Based on Phantom's "Polar" demo scheme.
    const ThemeColors LIGHT_COLORS {
        .window = QColor { 237, 236, 241 },
        .button = QColor { 237, 236, 241 },
        .base = QColor { 251, 252, 254 },
        .alternate_base = QColor { 234, 234, 238 },
        .text = QColor { 18, 18, 24 },
        .disabled_text = QColor { 140, 140, 145 },
        .placeholder_text = QColor { 140, 140, 145 },
        .highlight = QColor { 90, 97, 111 },
        .highlighted_text = QColor { 255, 255, 255 },
        .link = QColor { 42, 101, 199 },
    };

    // Based on Phantom's "Carbon" demo scheme.
    const ThemeColors DARK_COLORS {
        .window = QColor { 60, 61, 64 },
        .button = QColor { 74, 75, 80 },
        .base = QColor { 46, 47, 49 },
        .alternate_base = QColor { 41, 41, 43 },
        .text = QColor { 208, 209, 212 },
        .disabled_text = QColor { 120, 122, 125 },
        .placeholder_text = QColor { 130, 132, 136 },
        .highlight = QColor { 191, 199, 213 },
        .highlighted_text = QColor { 45, 44, 39 },
        .link = QColor { 130, 170, 230 },
    };

    // Every role is set explicitly: starting from QPalette() would inherit the platform palette.
    QPalette make_palette(const ThemeColors& colors)
    {
        QPalette palette { colors.text, colors.button, colors.button.lighter(150), colors.button.darker(200),
            colors.button.darker(150), colors.text, Qt::white, colors.base, colors.window };

        palette.setColor(QPalette::ButtonText, colors.text);
        palette.setColor(QPalette::AlternateBase, colors.alternate_base);
        palette.setColor(QPalette::PlaceholderText, colors.placeholder_text);
        palette.setColor(QPalette::Highlight, colors.highlight);
        palette.setColor(QPalette::HighlightedText, colors.highlighted_text);
        palette.setColor(QPalette::Link, colors.link);
        palette.setColor(QPalette::LinkVisited, colors.link.darker(120));
        palette.setColor(QPalette::ToolTipBase, colors.base);
        palette.setColor(QPalette::ToolTipText, colors.text);
        palette.setColor(QPalette::Shadow, colors.base.darker(300));

        palette.setColor(QPalette::Disabled, QPalette::WindowText, colors.disabled_text);
        palette.setColor(QPalette::Disabled, QPalette::Text, colors.disabled_text);
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, colors.disabled_text);
        palette.setColor(QPalette::Disabled, QPalette::PlaceholderText, colors.disabled_text);
        palette.setColor(QPalette::Disabled, QPalette::Highlight, colors.disabled_text);
        palette.setColor(QPalette::Disabled, QPalette::Button, colors.button.darker(107));

        // Phantom draws this as the shadow under disabled menu item text; keep it invisible.
        palette.setColor(QPalette::Disabled, QPalette::Light, Qt::transparent);

        return palette;
    }
#endif

    // Only touched on the UI thread, like every widget.
    bool installed = false;
    ThemeMode current_mode = ThemeMode::SYSTEM;

    bool wants_dark(ThemeMode mode)
    {
        switch (mode) {
        case ThemeMode::LIGHT:
            return false;
        case ThemeMode::DARK:
            return true;
        case ThemeMode::SYSTEM:
            break;
        }

        return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    }

    // The text size for the whole application, chat included.
    constexpr int FONT_PIXELS = 14;

#if BINGUSCHAT_STYLE == BINGUSCHAT_STYLE_QLEMENTINE
    // qlementine's small text (captions), a step below.
    constexpr int SMALL_FONT_PIXELS = 12;

    // Owned by the application once set.
    oclero::qlementine::QlementineStyle* qlementine = nullptr;

    // qlementine's theme at our text size (its own is 12 pixels).
    oclero::qlementine::Theme sized(oclero::qlementine::Theme theme)
    {
        theme.fontSize = FONT_PIXELS;
        theme.fontSizeMonospace = FONT_PIXELS;
        theme.fontSizeS1 = SMALL_FONT_PIXELS;
        theme.fontRegular.setPixelSize(FONT_PIXELS);
        theme.fontBold.setPixelSize(FONT_PIXELS);
        theme.fontMonospace.setPixelSize(FONT_PIXELS);
        theme.fontCaption.setPixelSize(SMALL_FONT_PIXELS);
        return theme;
    }
#endif

    void apply_theme()
    {
        if (!installed) {
            return;
        }

#if BINGUSCHAT_STYLE == BINGUSCHAT_STYLE_QLEMENTINE
        // qlementine draws from its theme, and sets the application's palette from it.
        qlementine->setTheme(sized(wants_dark(current_mode) ? oclero::qlementine::Theme::makeDark() : oclero::qlementine::Theme::makeLight()));
#else
        QApplication::setPalette(make_palette(wants_dark(current_mode) ? DARK_COLORS : LIGHT_COLORS));
#endif
    }

} // namespace

void install_style(QApplication& application)
{
    // QApplication::setStyle takes ownership of the style.
#if BINGUSCHAT_STYLE == BINGUSCHAT_STYLE_QLEMENTINE
    qlementine = new oclero::qlementine::QlementineStyle { &application };
    qlementine->setAnimationsEnabled(false);
    // Icons keep their own colors: avatars are pictures, not symbols to tint.
    qlementine->setAutoIconColor(oclero::qlementine::AutoIconColor::None);
    QApplication::setStyle(qlementine);
#else
    QApplication::setStyle(new PhantomStyle);

    QFont font = QApplication::font();
    font.setPixelSize(FONT_PIXELS);
    QApplication::setFont(font);
#endif

    installed = true;
    current_mode = ThemeMode::SYSTEM;
    apply_theme();

    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &application, [] {
        if (current_mode == ThemeMode::SYSTEM) {
            apply_theme();
        }
    });
}

void set_theme_mode(ThemeMode mode)
{
    current_mode = mode;
    apply_theme();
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

ThemeMode theme_mode() noexcept
{
    return current_mode;
}

} // namespace binguschat::ui
