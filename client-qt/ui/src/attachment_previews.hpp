// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

namespace binguschat::ui {

class Bridge;

// Downloaded image attachments, fetched with the guild session as their messages come into view.
class AttachmentPreviews : public QObject {
    Q_OBJECT

public:
    explicit AttachmentPreviews(Bridge& bridge, QObject* parent = nullptr);

    // The file once it is on this device; otherwise empty, and it is fetched once: `changed` says when.
    [[nodiscard]] QString file(const QString& origin, const QString& attachment_id, const QString& hash);

    // The same for a video's thumbnail, whose hash this is.
    [[nodiscard]] QString thumbnail(const QString& origin, const QString& attachment_id, const QString& hash);

    // Like `file`, but asks again after a download failed.
    [[nodiscard]] QString fetch(const QString& origin, const QString& attachment_id, const QString& hash);

signals:
    void changed();
    void failed(const QString& origin, const QString& attachment_id, const QString& message);

private:
    [[nodiscard]] QString find(const QString& key, const QString& origin, const QString& attachment_id, const QString& hash, bool thumbnail);

    Bridge& bridge_;
    QHash<QString, QString> files_;
    QHash<quint64, QString> waiting_;
    QSet<QString> asked_;
    QSet<QString> failed_;
};

} // namespace binguschat::ui
