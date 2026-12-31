// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/core.hpp>

#include <QByteArray>
#include <QCache>
#include <QObject>
#include <QSet>
#include <QString>

namespace binguschat::ui {

class Bridge;

// The files of Klipy's GIFs, in memory only: Klipy does not allow keeping copies.
class GifLibrary : public QObject {
    Q_OBJECT

public:
    explicit GifLibrary(Bridge& bridge, QObject* parent = nullptr);

    // The file, or an empty one while it downloads; `ready` or `failed` follows.
    [[nodiscard]] QByteArray image(const QString& url);

signals:
    void ready(const QString& url);
    void failed(const QString& url, binguschat::core::GifProblem problem);

private:
    Bridge& bridge_;
    QCache<QString, QByteArray> images_;
    QSet<QString> fetching_;
};

} // namespace binguschat::ui
