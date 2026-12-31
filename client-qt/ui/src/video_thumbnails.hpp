// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <optional>

namespace binguschat::ui {

class Bridge;

// The first picture of video attachments, made on this device from the start of each file. One at a
// time, the last one asked for first: the messages in view come before the ones scrolled past.
class VideoThumbnails : public QObject {
    Q_OBJECT

public:
    explicit VideoThumbnails(Bridge& bridge, QObject* parent = nullptr);
    ~VideoThumbnails() override;

    VideoThumbnails(const VideoThumbnails&) = delete;
    VideoThumbnails& operator=(const VideoThumbnails&) = delete;
    VideoThumbnails(VideoThumbnails&&) = delete;
    VideoThumbnails& operator=(VideoThumbnails&&) = delete;

    // The thumbnail once it is on this device; otherwise empty, and it is made once: `changed` says
    // when. It stays empty for a video that cannot be read. `size` is the attachment's, in bytes.
    [[nodiscard]] QString file(const QString& origin, const QString& attachment_id, qint64 size);

signals:
    void changed();

private:
    struct Video {
        QString origin;
        QString attachment_id;
        qint64 size = 0;
    };

    // The parts of the current video, and its decoder once they are here.
    class Parts;

    void next();
    void add_part(const QString& path);
    void decode();
    void finish(const QString& file);

    Bridge& bridge_;

    // Empty while a thumbnail is being made, and when there is none.
    QHash<QString, QString> files_;

    QList<Video> queue_;
    std::optional<Video> current_;
    quint64 request_ = 0;
    qint64 offset_ = 0;
    QPointer<Parts> parts_;
    QTimer deadline_;
};

} // namespace binguschat::ui
