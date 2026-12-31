// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

namespace binguschat::ui {

// The GIFs the user saved, on this computer only. The window saves its changes as a setting and
// restores them when they arrive.
class SavedGifs : public QObject {
    Q_OBJECT

public:
    [[nodiscard]] static SavedGifs& instance();

    // Newest first.
    [[nodiscard]] const QList<GifInfo>& gifs() const noexcept { return gifs_; }
    [[nodiscard]] bool contains(const QString& url) const;

    // Saves a GIF, or removes one saved.
    void toggle(const GifInfo& gif);

    void restore(const QHash<QString, QString>& settings);

signals:
    void changed();
    void setting_changed(const QString& key, const QString& value);

private:
    SavedGifs() = default;

    QList<GifInfo> gifs_;
};

} // namespace binguschat::ui
