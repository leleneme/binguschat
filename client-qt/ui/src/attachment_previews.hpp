// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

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
    [[nodiscard]] QString file(const QString& origin, const QString& attachment_id);

    // Like `file`, but asks again after a download failed.
    [[nodiscard]] QString fetch(const QString& origin, const QString& attachment_id);

signals:
    void changed();
    void failed(const QString& origin, const QString& attachment_id, const QString& message);

private:
    Bridge& bridge_;
    QHash<QString, QString> files_;
    QHash<quint64, QString> waiting_;
    QSet<QString> asked_;
    QSet<QString> failed_;
};

} // namespace binguschat::ui
