// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "attachment_previews.hpp"

#include "bridge.hpp"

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
{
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
    if (failed_.remove(preview_key(origin, attachment_id))) {
        asked_.remove(preview_key(origin, attachment_id));
    }

    return file(origin, attachment_id);
}

} // namespace binguschat::ui
