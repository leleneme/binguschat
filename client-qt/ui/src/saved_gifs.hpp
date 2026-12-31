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

    // Where the GIFs saved from files are copied to; without one they cannot be saved.
    void set_directory(const QString& directory);
    [[nodiscard]] bool can_keep_files() const { return !directory_.isEmpty(); }

    // What identifies a GIF saved from a file: the same for every file with this content. Empty when
    // the file cannot be read.
    [[nodiscard]] QString key_of(const QString& file) const;

    // Like toggle, for a file, which is copied. `name` is what it is called when sent.
    void toggle_file(const QString& file, const QString& name, QSize size);

    // The copy for a key; empty when there is none.
    [[nodiscard]] QString file_of(const QString& key) const;

    void restore(const QHash<QString, QString>& settings);

signals:
    void changed();
    void setting_changed(const QString& key, const QString& value);
    void failed(const QString& message);

private:
    SavedGifs() = default;

    void remove_unused_files() const;

    QList<GifInfo> gifs_;
    QString directory_;
    mutable QHash<QString, QString> keys_;
};

} // namespace binguschat::ui
