// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "saved_gifs.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace binguschat::ui {

namespace {

    const QString SAVED_SETTING = QStringLiteral("gifs.saved");

    QJsonObject to_json(const GifInfo& gif)
    {
        return {
            { QStringLiteral("title"), gif.title },
            { QStringLiteral("url"), gif.url },
            { QStringLiteral("preview"), gif.preview },
            { QStringLiteral("width"), gif.size.width() },
            { QStringLiteral("height"), gif.size.height() },
        };
    }

    GifInfo from_json(const QJsonObject& json)
    {
        return {
            .title = json[QStringLiteral("title")].toString(),
            .url = json[QStringLiteral("url")].toString(),
            .preview = json[QStringLiteral("preview")].toString(),
            .size = { json[QStringLiteral("width")].toInt(), json[QStringLiteral("height")].toInt() },
        };
    }

} // namespace

SavedGifs& SavedGifs::instance()
{
    static SavedGifs saved;
    return saved;
}

bool SavedGifs::contains(const QString& url) const
{
    return std::ranges::contains(gifs_, url, &GifInfo::url);
}

void SavedGifs::toggle(const GifInfo& gif)
{
    if (gifs_.removeIf([&](const GifInfo& saved) { return saved.url == gif.url; }) == 0) {
        gifs_.prepend(gif);
    }

    QJsonArray array;

    for (const GifInfo& saved : gifs_) {
        array.append(to_json(saved));
    }

    emit setting_changed(SAVED_SETTING, QString::fromUtf8(QJsonDocument { array }.toJson(QJsonDocument::Compact)));
    emit changed();
}

void SavedGifs::restore(const QHash<QString, QString>& settings)
{
    gifs_.clear();

    for (const QJsonValue& value : QJsonDocument::fromJson(settings.value(SAVED_SETTING).toUtf8()).array()) {
        GifInfo gif = from_json(value.toObject());

        if (!gif.url.isEmpty() && !gif.preview.isEmpty()) {
            gifs_.push_back(std::move(gif));
        }
    }

    emit changed();
}

} // namespace binguschat::ui
