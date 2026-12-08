// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace binguschat::ui {

// Emoji drawn as Twemoji in QML, as the rest of the client draws them.
class EmojiMarkup : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Emoji)
    QML_SINGLETON

public:
    explicit EmojiMarkup(QObject* parent = nullptr);

    // Plain `text` as styled text, its emoji as pictures `size` pixels high.
    Q_INVOKABLE static QString markup(const QString& text, int size);

    // The picture of `text` when it is one emoji, else empty.
    Q_INVOKABLE static QString source(const QString& text);
};

} // namespace binguschat::ui
