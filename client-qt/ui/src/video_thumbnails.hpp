// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

#include <memory>

namespace binguschat::ui {

// Pictures of videos on this device, made to be sent with them, one at a time.
class VideoThumbnails : public QObject {
    Q_OBJECT

public:
    // Without a directory there are no thumbnails.
    explicit VideoThumbnails(QString directory, QObject* parent = nullptr);
    ~VideoThumbnails() override;

    // Where the video's thumbnail is or will be, starting to make it if needed; empty for files that
    // are no videos and videos that cannot be read.
    [[nodiscard]] QString path(const QString& video);

    // The thumbnail once it is made; empty until `changed`.
    [[nodiscard]] QString file(const QString& video);

signals:
    void changed();

private:
    struct Job;

    struct Entry {
        QString path;
        bool ready = false;
    };

    void next();
    void save(const QImage& image);
    void finish(bool made);

    QString directory_;

    // By the video's path, size and time of change.
    QHash<QString, Entry> entries_;
    QList<std::pair<QString, QString>> queue_;
    std::unique_ptr<Job> job_;
    QTimer deadline_;
    QThreadPool writer_;
};

} // namespace binguschat::ui
