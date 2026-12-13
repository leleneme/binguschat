// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QQuickPaintedItem>
#include <QString>
#include <QtQmlIntegration>

namespace binguschat::ui {

// A custom emoji's picture file, centered in the item and as large as fits, moving when it is
// animated (EmojiAnimator). Without a readable file it draws nothing.
class AnimatedEmoji : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT

    // A file URL, or a path.
    Q_PROPERTY(QString source READ source WRITE set_source NOTIFY source_changed)

public:
    explicit AnimatedEmoji(QQuickItem* parent = nullptr);

    [[nodiscard]] QString source() const { return source_; }
    void set_source(const QString& source);

    void paint(QPainter* painter) override;

signals:
    void source_changed();

private:
    QString source_;
    QString file_;
};

} // namespace binguschat::ui
