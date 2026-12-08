// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "message_list.hpp"

#include <QPointer>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace binguschat::ui {

// A message's formatted text, as the list lays it out, with its part of the selection. Its height
// is the text's.
class FormattedText : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(binguschat::ui::MessageList* list READ list WRITE set_list NOTIFY list_changed)
    Q_PROPERTY(QString key READ key WRITE set_key NOTIFY key_changed)

    // The row's version: the text is laid out again when it changes.
    Q_PROPERTY(quint64 version READ version WRITE set_version NOTIFY version_changed)

    // Drawn quiet, for unsent and deleted messages.
    Q_PROPERTY(bool quiet READ quiet WRITE set_quiet NOTIFY quiet_changed)

public:
    explicit FormattedText(QQuickItem* parent = nullptr);

    [[nodiscard]] MessageList* list() const;
    void set_list(MessageList* list);
    [[nodiscard]] QString key() const;
    void set_key(const QString& key);
    [[nodiscard]] quint64 version() const noexcept;
    void set_version(quint64 version);
    [[nodiscard]] bool quiet() const noexcept;
    void set_quiet(bool quiet);

    void paint(QPainter* painter) override;

signals:
    void list_changed();
    void key_changed();
    void version_changed();
    void quiet_changed();

private:
    void relayout();

    QPointer<MessageList> list_;
    QString key_;
    quint64 version_ = 0;
    bool quiet_ = false;
};

} // namespace binguschat::ui
