// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "saved_gifs.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

namespace binguschat::ui {

namespace {

    const QString SAVED_SETTING = QStringLiteral("gifs.saved");
    const QString FILE_KEY = QStringLiteral("file:");

    // A name every system takes, as the GIF keeps it when it is sent.
    QString plain_name(const QString& name)
    {
        QFileInfo info { name };
        QString base;

        for (QChar c : info.completeBaseName().left(60)) {
            base += c.isLetterOrNumber() || c == u'-' || c == u'_' ? c : u'_';
        }

        return (base.isEmpty() ? QStringLiteral("gif") : base) + (info.suffix() == QLatin1String("webp") ? QStringLiteral(".webp") : QStringLiteral(".gif"));
    }

    QJsonObject to_json(const GifInfo& gif)
    {
        return {
            { QStringLiteral("title"), gif.title },
            { QStringLiteral("url"), gif.url },
            { QStringLiteral("preview"), gif.preview },
            { QStringLiteral("width"), gif.size.width() },
            { QStringLiteral("height"), gif.size.height() },
            { QStringLiteral("file"), gif.file.isEmpty() ? QString { } : QFileInfo { gif.file }.fileName() },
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

void SavedGifs::set_directory(const QString& directory)
{
    directory_ = directory;
}

QString SavedGifs::key_of(const QString& file) const
{
    if (auto known = keys_.constFind(file); known != keys_.cend()) {
        return *known;
    }

    QFile content { file };
    QCryptographicHash hash { QCryptographicHash::Sha256 };

    if (!content.open(QIODevice::ReadOnly) || !hash.addData(&content)) {
        return { };
    }

    return *keys_.insert(file, FILE_KEY + QString::fromLatin1(hash.result().toHex()));
}

QString SavedGifs::file_of(const QString& key) const
{
    auto found = std::ranges::find(gifs_, key, &GifInfo::url);
    return found == gifs_.end() ? QString { } : found->file;
}

void SavedGifs::toggle_file(const QString& file, const QString& name, QSize size)
{
    QString key = key_of(file);

    if (key.isEmpty() || !can_keep_files()) {
        emit failed(qtTrId("gif.file_cannot_read"));
        return;
    }

    if (contains(key)) {
        toggle({ .title = { }, .url = key, .preview = { }, .size = { } });
        return;
    }

    // One folder per GIF, so that each keeps its name.
    QDir folder { directory_ + u'/' + key.sliced(FILE_KEY.size()) };
    QString copy = folder.filePath(plain_name(name));

    if (!folder.mkpath(QStringLiteral(".")) || (!QFile::exists(copy) && !QFile::copy(file, copy))) {
        emit failed(qtTrId("gif.gif_cannot_copied"));
        return;
    }

    toggle({ .title = name, .url = key, .preview = key, .size = size, .file = copy });
}

void SavedGifs::remove_unused_files() const
{
    static const QRegularExpression HASH { QStringLiteral("^[0-9a-f]{64}$") };

    QDir directory { directory_ };

    for (const QString& name : directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (HASH.match(name).hasMatch() && !contains(FILE_KEY + name)) {
            QDir { directory.filePath(name) }.removeRecursively();
        }
    }
}

void SavedGifs::restore(const QHash<QString, QString>& settings)
{
    gifs_.clear();

    QJsonDocument saved = QJsonDocument::fromJson(settings.value(SAVED_SETTING).toUtf8());

    for (const QJsonValue& value : saved.array()) {
        QJsonObject json = value.toObject();
        GifInfo gif = from_json(json);

        if (gif.url.startsWith(FILE_KEY)) {
            QString name = QFileInfo { json[QStringLiteral("file")].toString() }.fileName();
            gif.file = directory_ + u'/' + gif.url.sliced(FILE_KEY.size()) + u'/' + name;

            if (!can_keep_files() || name.isEmpty() || !QFile::exists(gif.file)) {
                continue;
            }
        }

        if (!gif.url.isEmpty() && !gif.preview.isEmpty()) {
            gifs_.push_back(std::move(gif));
        }
    }

    // Copies of removed GIFs stay until now, as a message with one may still be sending.
    if (saved.isArray() && can_keep_files()) {
        remove_unused_files();
    }

    emit changed();
}

} // namespace binguschat::ui
