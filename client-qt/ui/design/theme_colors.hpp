// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QColor>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace binguschat::ui {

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

// The current theme's colors, for QML as the Colors singleton, which Theme gives each its job.
class ThemeColors : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Colors)
    QML_SINGLETON

    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    Q_PROPERTY(QColor content READ content NOTIFY changed)
    Q_PROPERTY(QColor raised READ raised NOTIFY changed)
    Q_PROPERTY(QColor sidebar READ sidebar NOTIFY changed)
    Q_PROPERTY(QColor rail READ rail NOTIFY changed)
    Q_PROPERTY(QColor line READ line NOTIFY changed)
    Q_PROPERTY(QColor line_soft READ line_soft NOTIFY changed)
    Q_PROPERTY(QColor text READ text NOTIFY changed)
    Q_PROPERTY(QColor text_2 READ text_2 NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor select_top READ select_top NOTIFY changed)
    Q_PROPERTY(QColor select_bottom READ select_bottom NOTIFY changed)
    Q_PROPERTY(QColor hover READ hover NOTIFY changed)
    Q_PROPERTY(QColor error READ error NOTIFY changed)
    Q_PROPERTY(QColor badge READ badge NOTIFY changed)
    Q_PROPERTY(QColor online READ online NOTIFY changed)
    Q_PROPERTY(QColor offline READ offline NOTIFY changed)
    Q_PROPERTY(QColor caution READ caution NOTIFY changed)

public:
    explicit ThemeColors(QObject* parent = nullptr);
    ~ThemeColors() override;

    ThemeColors(const ThemeColors&) = delete;
    ThemeColors& operator=(const ThemeColors&) = delete;
    ThemeColors(ThemeColors&&) = delete;
    ThemeColors& operator=(ThemeColors&&) = delete;

    // The application's theme changed to `tokens`.
    static void set(const ThemeTokens& tokens, bool dark);

    [[nodiscard]] static const ThemeTokens& current();
    [[nodiscard]] static bool dark();

    [[nodiscard]] QColor content() const { return current().content; }
    [[nodiscard]] QColor raised() const { return current().raised; }
    [[nodiscard]] QColor sidebar() const { return current().sidebar; }
    [[nodiscard]] QColor rail() const { return current().rail; }
    [[nodiscard]] QColor line() const { return current().line; }
    [[nodiscard]] QColor line_soft() const { return current().line_soft; }
    [[nodiscard]] QColor text() const { return current().text; }
    [[nodiscard]] QColor text_2() const { return current().text_2; }
    [[nodiscard]] QColor accent() const { return current().accent; }
    [[nodiscard]] QColor select_top() const { return current().select_top; }
    [[nodiscard]] QColor select_bottom() const { return current().select_bottom; }
    [[nodiscard]] QColor hover() const { return current().hover; }
    [[nodiscard]] QColor error() const { return current().error; }
    [[nodiscard]] QColor badge() const { return current().badge; }
    [[nodiscard]] QColor online() const { return current().online; }
    [[nodiscard]] QColor offline() const { return current().offline; }
    [[nodiscard]] QColor caution() const { return current().caution; }

signals:
    void changed();
};

} // namespace binguschat::ui
