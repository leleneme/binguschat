// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "video_thumbnails.hpp"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

namespace binguschat::ui {

class Bridge;

// Downloaded attachments: images, fetched with the guild session as their messages come into view, and
// videos once they are played.
class AttachmentPreviews : public QObject {
    Q_OBJECT

public:
    explicit AttachmentPreviews(Bridge& bridge, QObject* parent = nullptr);

    // The file once it is on this device; otherwise empty, and it is fetched once: `changed` says when.
    [[nodiscard]] QString file(const QString& origin, const QString& attachment_id);

    // Like `file`, but asks again after a download failed or its file was deleted.
    [[nodiscard]] QString fetch(const QString& origin, const QString& attachment_id);

    // Like `file`, for a video's thumbnail; `size` is the attachment's, in bytes.
    [[nodiscard]] QString thumbnail(const QString& origin, const QString& attachment_id, qint64 size);

signals:
    void changed();
    void failed(const QString& origin, const QString& attachment_id, const QString& message);

private:
    Bridge& bridge_;
    VideoThumbnails thumbnails_;
    QHash<QString, QString> files_;
    QHash<quint64, QString> waiting_;
    QSet<QString> asked_;
    QSet<QString> failed_;
};

} // namespace binguschat::ui
