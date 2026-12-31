// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "attachment_previews.hpp"

#include "bridge.hpp"

#include <QFile>

namespace binguschat::ui {

namespace {

    QString preview_key(const QString& origin, const QString& attachment_id)
    {
        return origin + u'\n' + attachment_id;
    }

} // namespace

AttachmentPreviews::AttachmentPreviews(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , thumbnails_ { bridge }
{
    connect(&thumbnails_, &VideoThumbnails::changed, this, &AttachmentPreviews::changed);

    connect(&bridge_, &Bridge::attachment_ready, this, [this](quint64 request, const QString& path) {
        if (auto key = waiting_.take(request); !key.isEmpty()) {
            files_.insert(key, path);
            emit changed();
        }
    });

    // A failed download keeps its placeholder; opening the picture tries again.
    connect(&bridge_, &Bridge::attachment_failed, this, [this](quint64 request, const QString& message) {
        if (auto key = waiting_.take(request); !key.isEmpty()) {
            failed_.insert(key);

            auto parts = key.split(u'\n');
            emit failed(parts.value(0), parts.value(1), message);
        }
    });
}

QString AttachmentPreviews::file(const QString& origin, const QString& attachment_id)
{
    if (origin.isEmpty() || attachment_id.isEmpty()) {
        return { };
    }

    QString key = preview_key(origin, attachment_id);

    if (auto found = files_.constFind(key); found != files_.constEnd()) {
        return *found;
    }

    if (!asked_.contains(key)) {
        // A busy core is asked again on the next paint.
        if (quint64 request = bridge_.fetch_attachment(origin, attachment_id); request != 0) {
            asked_.insert(key);
            waiting_.insert(request, key);
        }
    }

    return { };
}

QString AttachmentPreviews::fetch(const QString& origin, const QString& attachment_id)
{
    QString key = preview_key(origin, attachment_id);

    if (failed_.remove(key)) {
        asked_.remove(key);
    }

    // The core's cache sweep may have deleted it since.
    if (auto found = files_.constFind(key); found != files_.constEnd() && !QFile::exists(*found)) {
        files_.erase(found);
        asked_.remove(key);
    }

    return file(origin, attachment_id);
}

QString AttachmentPreviews::thumbnail(const QString& origin, const QString& attachment_id, qint64 size)
{
    return thumbnails_.file(origin, attachment_id, size);
}

} // namespace binguschat::ui
