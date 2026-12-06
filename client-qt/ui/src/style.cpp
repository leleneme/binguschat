// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "style.hpp"

#include <QApplication>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>
#include <QStyleHints>

#include <algorithm>
#include <array>
#include <cmath>

namespace binguschat::ui {

namespace {

    // Every class Qt gives a platform theme font (QApplication's widget font hash).
    constexpr std::array THEMED_CLASSES {
        "QAbstractButton",
        "QAbstractItemView",
        "QCheckBox",
        "QComboBox",
        "QComboLineEdit",
        "QComboMenuItem",
        "QDockWidgetTitle",
        "QGroupBox",
        "QHeaderView",
        "QLabel",
        "QListView",
        "QMdiSubWindowTitleBar",
        "QMenu",
        "QMenuBar",
        "QMenuItem",
        "QMessageBox",
        "QMiniFont",
        "QPushButton",
        "QRadioButton",
        "QSmallFont",
        "QStatusBar",
        "QTabBar",
        "QTipLabel",
        "QToolButton",
    };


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

    struct Tokens {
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

    QColor rgba(int red, int green, int blue, double alpha)
    {
        return QColor { red, green, blue, static_cast<int>(std::lround(alpha * 255)) };
    }

    QColor scaled(QColor color, float factor)
    {
        return QColor::fromRgbF(color.redF() * factor, color.greenF() * factor, color.blueF() * factor);
    }

    QColor over(QColor top, QColor bottom)
    {
        float alpha = top.alphaF();
        auto mix = [&](float a, float b) { return a * alpha + b * (1 - alpha); };
        return QColor::fromRgbF(mix(top.redF(), bottom.redF()), mix(top.greenF(), bottom.greenF()), mix(top.blueF(), bottom.blueF()));
    }

    const Tokens LIGHT {
        .chrome_top = QColor { 0xe9e9e9 },
        .chrome_bottom = QColor { 0xcfcfcf },
        .sidebar = QColor { 0xdfe4ea },
        .rail = scaled(QColor { 0xdfe4ea }, 0.94F),
        .content = QColor { 0xffffff },
        .raised = QColor { 0xf6f6f6 },
        .line = rgba(0, 0, 0, 0.22),
        .line_soft = rgba(0, 0, 0, 0.08),
        .text = QColor { 0x1d1d1f },
        .text_2 = QColor { 0x6e6e73 },
        .accent = QColor { 0x3a78d8 },
        .select_top = QColor { 0x6aa0e6 },
        .select_bottom = QColor { 0x3a72cc },
        .control_top = rgba(255, 255, 255, 0.9),
        .control_bottom = rgba(255, 255, 255, 0.55),
        .control_line = rgba(0, 0, 0, 0.22),
        .hover = rgba(0, 0, 0, 0.05),
        .tab_bottom = scaled(QColor { 0xcfcfcf }, 0.88F),
        .tab_hover = rgba(255, 255, 255, 0.14),
        .scroll = rgba(0, 0, 0, 0.28),
        .error = QColor { 0xd8, 0x3c, 0x3e },
        .badge = QColor { 0xd9, 0x3b, 0x3b },
        .online = QColor { 0x2f, 0x9e, 0x44 },
        .offline = QColor { 0xd8, 0x3c, 0x3e },
        .caution = QColor { 0xc2, 0x85, 0x0c },
    };

    const Tokens DARK {
        .chrome_top = QColor { 0x3c3c3f },
        .chrome_bottom = QColor { 0x2c2c2e },
        .sidebar = QColor { 0x24272b },
        .rail = scaled(QColor { 0x24272b }, 0.82F),
        .content = QColor { 0x1b1c1e },
        .raised = QColor { 0x242527 },
        .line = rgba(0, 0, 0, 0.6),
        .line_soft = rgba(255, 255, 255, 0.07),
        .text = QColor { 0xe8e8ea },
        .text_2 = QColor { 0x98989f },
        .accent = QColor { 0x5b9bf0 },
        .select_top = QColor { 0x4a7fd0 },
        .select_bottom = QColor { 0x2f5fae },
        .control_top = rgba(255, 255, 255, 0.09),
        .control_bottom = rgba(255, 255, 255, 0.06),
        .control_line = rgba(0, 0, 0, 0.4),
        .hover = rgba(255, 255, 255, 0.04),
        .tab_bottom = scaled(QColor { 0x2c2c2e }, 0.88F),
        .tab_hover = rgba(255, 255, 255, 0.03),
        .scroll = rgba(255, 255, 255, 0.22),
        .error = QColor { 0xff, 0x8a, 0x8a },
        .badge = QColor { 0xd9, 0x3b, 0x3b },
        .online = QColor { 0x3f, 0xb9, 0x50 },
        .offline = QColor { 0xf0, 0x52, 0x4f },
        .caution = QColor { 0xf0, 0xb2, 0x32 },
    };

    QPalette palette_for(const Tokens& tokens)
    {
        QPalette palette;
        QColor mid = over(tokens.line_soft, tokens.content);

        palette.setColor(QPalette::Window, tokens.sidebar);
        palette.setColor(QPalette::WindowText, tokens.text);
        palette.setColor(QPalette::Base, tokens.content);
        palette.setColor(QPalette::AlternateBase, tokens.raised);
        palette.setColor(QPalette::Text, tokens.text);
        palette.setColor(QPalette::Button, tokens.raised);
        palette.setColor(QPalette::ButtonText, tokens.text);
        palette.setColor(QPalette::PlaceholderText, tokens.text_2);
        palette.setColor(QPalette::Highlight, tokens.select_bottom);
        palette.setColor(QPalette::HighlightedText, Qt::white);
        palette.setColor(QPalette::Link, tokens.accent);
        palette.setColor(QPalette::LinkVisited, tokens.accent);
        palette.setColor(QPalette::ToolTipBase, tokens.raised);
        palette.setColor(QPalette::ToolTipText, tokens.text);
        palette.setColor(QPalette::Mid, over(tokens.line, tokens.content));
        palette.setColor(QPalette::Midlight, mid);
        palette.setColor(QPalette::Light, tokens.content);
        palette.setColor(QPalette::Dark, over(tokens.line, tokens.sidebar));
        palette.setColor(QPalette::Shadow, over(tokens.line, tokens.chrome_bottom));

        for (auto role : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText }) {
            palette.setColor(QPalette::Disabled, role, tokens.text_2);
        }

        return palette;
    }

    QString css(const QColor& color)
    {
        return QStringLiteral("rgba(%1, %2, %3, %4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
    }

    QString fill_in(QString sheet, const Tokens& tokens)
    {
        // Longest names first, so @text-2 is not taken for @text.
        const std::array<std::pair<const char*, QColor>, 24> names = { {
            { "@control-bottom", tokens.control_bottom },
            { "@select-bottom", tokens.select_bottom },
            { "@chrome-bottom", tokens.chrome_bottom },
            { "@control-line", tokens.control_line },
            { "@control-top", tokens.control_top },
            { "@select-top", tokens.select_top },
            { "@chrome-top", tokens.chrome_top },
            { "@tab-bottom", tokens.tab_bottom },
            { "@line-soft", tokens.line_soft },
            { "@tab-hover", tokens.tab_hover },
            { "@sidebar", tokens.sidebar },
            { "@content", tokens.content },
            { "@raised", tokens.raised },
            { "@accent", tokens.accent },
            { "@text-2", tokens.text_2 },
            { "@scroll", tokens.scroll },
            { "@error", tokens.error },
            { "@badge", tokens.badge },
            { "@online", tokens.online },
            { "@offline", tokens.offline },
            { "@hover", tokens.hover },
            { "@rail", tokens.rail },
            { "@line", tokens.line },
            { "@text", tokens.text },
        } };

        for (const auto& [name, color] : names) {
            sheet.replace(QLatin1StringView { name }, css(color));
        }

        return sheet;
    }

    // BINGUSCHAT_STYLE_SHEET names a file to use instead of the built-in sheet, reloaded on save.
    QString sheet_path()
    {
        QString path = qEnvironmentVariable("BINGUSCHAT_STYLE_SHEET");
        return path.isEmpty() ? QStringLiteral(":/style/binguschat.qss") : path;
    }

    QString read_sheet()
    {
        QFile file { sheet_path() };
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString { };
    }

    bool installed = false;
    ThemeMode current_mode = ThemeMode::SYSTEM;
    QString sheet;

    bool dark()
    {
        return current_mode == ThemeMode::DARK
            || (current_mode == ThemeMode::SYSTEM && QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    }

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

        const Tokens& tokens = dark() ? DARK : LIGHT;
        QApplication::setPalette(palette_for(tokens));
        qApp->setStyleSheet(fill_in(sheet, tokens));

        // Setting a style sheet reloads the platform theme's fonts for each widget class (GTK's
        // makes buttons bold), and those win over the application font.
        QFont font { SANS_FAMILY };
        font.setPixelSize(FONT_PIXELS);
        QApplication::setFont(font);

        for (const char* name : THEMED_CLASSES) {
            QApplication::setFont(font, name);
        }
    }

} // namespace

void install_style(QApplication& application)
{
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    for (const char* file : FONT_FILES) {
        QFontDatabase::addApplicationFont(QString::fromLatin1(file));
    }

    installed = true;
    current_mode = ThemeMode::SYSTEM;
    sheet = read_sheet();
    apply_theme();

    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &application, [] {
        if (current_mode == ThemeMode::SYSTEM) {
            apply_theme();
        }
    });

    if (!sheet_path().startsWith(u':')) {
        auto* watcher = new QFileSystemWatcher { { sheet_path() }, &application };

        QObject::connect(watcher, &QFileSystemWatcher::fileChanged, &application, [watcher](const QString& path) {
            // Editors replace the file on save; watch the new one.
            if (!watcher->files().contains(path)) {
                watcher->addPath(path);
            }

            sheet = read_sheet();
            apply_theme();
        });
    }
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

ControlColors control_colors()
{
    const Tokens& tokens = dark() ? DARK : LIGHT;
    return { tokens.control_top, tokens.control_bottom, tokens.control_line, tokens.line, tokens.accent };
}

QColor error_color()
{
    return (dark() ? DARK : LIGHT).error;
}

QColor online_color()
{
    return (dark() ? DARK : LIGHT).online;
}

QColor caution_color()
{
    return (dark() ? DARK : LIGHT).caution;
}

QColor badge_color()
{
    return (dark() ? DARK : LIGHT).badge;
}

QFont monospace_font()
{
    QFont font { MONO_FAMILY };
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(FONT_PIXELS);
    return font;
}

QFont bold_font(QFont font)
{
    font.setWeight(QFont::DemiBold);
    font.setVariableAxis(QFont::Tag { "wght" }, 600.0F);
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
