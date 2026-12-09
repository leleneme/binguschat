// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QObject>
#include <QString>
#include <QtQmlIntegration>

namespace binguschat::ui {

// What a panel of messages found away from their channel shows around them, for its QML: a title
// with an icon and a quiet detail, and a line in place of the messages while there are none.
class FoundPanel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the pins and search panels")

    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString icon READ icon CONSTANT)

    // Floating over the window, with its own surface; else beside the messages.
    Q_PROPERTY(bool floating READ floating CONSTANT)

    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)

public:
    FoundPanel(QString title, QString icon, bool floating, QObject* parent = nullptr);

    [[nodiscard]] QString title() const { return title_; }
    [[nodiscard]] QString icon() const { return icon_; }
    [[nodiscard]] bool floating() const noexcept { return floating_; }
    [[nodiscard]] QString detail() const { return detail_; }
    [[nodiscard]] QString status() const { return status_; }

    void set_detail(const QString& detail);
    void set_status(const QString& status);

signals:
    void changed();
    void close_requested();

private:
    QString title_;
    QString icon_;
    bool floating_ = false;
    QString detail_;
    QString status_;
};

} // namespace binguschat::ui
