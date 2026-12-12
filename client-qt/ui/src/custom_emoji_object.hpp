// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QAbstractTextDocumentLayout>
#include <QFont>
#include <QObject>
#include <QSizeF>
#include <QTextCharFormat>

namespace binguschat::ui {

// A custom emoji in the composer's document: one object replacement character whose format holds the
// emoji's ID and name. It takes the room of an emoji in the text; the picture is drawn over it
// (TwemojiOverlay), as standard emoji are.
class CustomEmojiObject : public QObject, public QTextObjectInterface {
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    static constexpr int TYPE = QTextFormat::UserObject + 1;
    static constexpr int ID = QTextFormat::UserProperty + 1;
    static constexpr int NAME = QTextFormat::UserProperty + 2;

    explicit CustomEmojiObject(QObject* parent = nullptr);

    [[nodiscard]] static QTextCharFormat format(const QString& id, const QString& name, const QFont& font);

    // The ID of the emoji a character format stands for; empty for other formats.
    [[nodiscard]] static QString id_of(const QTextCharFormat& format);

    // The picture's side for text in `font`, and the room it takes in a line.
    [[nodiscard]] static int picture_size(const QFont& font);
    [[nodiscard]] static qreal advance(const QFont& font);

    QSizeF intrinsicSize(QTextDocument* document, int position, const QTextFormat& format) override;
    void drawObject(QPainter* painter, const QRectF& rect, QTextDocument* document, int position, const QTextFormat& format) override;
};

} // namespace binguschat::ui
