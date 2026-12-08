// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;

namespace binguschat::ui {

// The one QML engine every Qt Quick view in the application shares. It serves Feather icons as
// image://icon/<name>?color=<color> and avatars as the URL avatar_url makes.
[[nodiscard]] QQmlEngine& quick_engine();

// A member's avatar: the picture in `file` when there is one, else the initials of `name` on the
// color `key` picks, as paint_avatar draws them.
[[nodiscard]] QString avatar_url(const QString& file, const QString& name, const QString& key);

// The widget theme's colors, for QML. They change with the theme.
class ThemeColors : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Colors)
    QML_SINGLETON

    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    Q_PROPERTY(QColor content READ content NOTIFY changed)
    Q_PROPERTY(QColor raised READ raised NOTIFY changed)
    Q_PROPERTY(QColor sidebar READ sidebar NOTIFY changed)
    Q_PROPERTY(QColor line READ line NOTIFY changed)
    Q_PROPERTY(QColor line_soft READ line_soft NOTIFY changed)
    Q_PROPERTY(QColor text READ text NOTIFY changed)
    Q_PROPERTY(QColor text_2 READ text_2 NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor hover READ hover NOTIFY changed)
    Q_PROPERTY(QColor error READ error NOTIFY changed)
    Q_PROPERTY(QColor online READ online NOTIFY changed)
    Q_PROPERTY(QColor badge READ badge NOTIFY changed)

public:
    explicit ThemeColors(QObject* parent = nullptr);

    [[nodiscard]] static bool dark();
    [[nodiscard]] static QColor content();
    [[nodiscard]] static QColor raised();
    [[nodiscard]] static QColor sidebar();
    [[nodiscard]] static QColor line();
    [[nodiscard]] static QColor line_soft();
    [[nodiscard]] static QColor text();
    [[nodiscard]] static QColor text_2();
    [[nodiscard]] static QColor accent();
    [[nodiscard]] static QColor hover();
    [[nodiscard]] static QColor error();
    [[nodiscard]] static QColor online();
    [[nodiscard]] static QColor badge();

signals:
    void changed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
};

} // namespace binguschat::ui
