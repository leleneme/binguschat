// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "markdown.hpp"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>

namespace binguschat::ui {

class Bridge;

// Whether linked images load without asking, which shows the reader's IP address to the website they
// are on. The window saves its changes as a setting and restores them when they arrive.
class LinkedImagePreference : public QObject {
    Q_OBJECT

public:
    [[nodiscard]] static LinkedImagePreference& instance();

    [[nodiscard]] bool load_all() const noexcept { return load_all_; }
    void set_load_all(bool load_all);

    void restore(const QHash<QString, QString>& settings);

signals:
    void changed();
    void setting_changed(const QString& key, const QString& value);

private:
    LinkedImagePreference() = default;

    bool load_all_ = true;
};

struct LinkedImage {
    enum class State {
        // Loads only when the reader asks.
        BLOCKED,
        LOADING,
        READY,
        FAILED,
    };

    State state = State::LOADING;
    QString file;

    // In pixels, once READY.
    QSize size;
};

// The images that messages link to, downloaded as their messages come into view.
class LinkedImages : public QObject {
    Q_OBJECT

public:
    explicit LinkedImages(Bridge& bridge, QObject* parent = nullptr);

    // The https links in a message that name an image format, without repeats. Links behind a text of
    // their own and hidden ones stay links.
    [[nodiscard]] static QStringList links_in(const markdown::Document& document);

    // Whether the message is one such link and nothing else.
    [[nodiscard]] static bool only_link(const markdown::Document& document);

    // Whether a URL is on Klipy, whose images load whatever the preference: the app talks to it anyway.
    [[nodiscard]] static bool on_klipy(const QString& url);

    // What to call the image a link names, with its format as the ending.
    [[nodiscard]] static QString file_name(const QString& link);

    [[nodiscard]] LinkedImage find(const QString& url) const;

    // The image came into view: downloads it, unless it is blocked or was asked for already.
    void load(const QString& url);

    // The reader asked for a blocked image.
    void allow(const QString& url);

signals:
    void changed();

private:
    Bridge& bridge_;
    QHash<QString, LinkedImage> images_;
    QHash<quint64, QString> waiting_;
    QSet<QString> allowed_;
};

} // namespace binguschat::ui
