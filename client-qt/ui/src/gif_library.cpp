// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "gif_library.hpp"

#include "bridge.hpp"
#include "linked_images.hpp"
#include "saved_gifs.hpp"

#include <QFile>

namespace binguschat::ui {

namespace {

    constexpr qsizetype MAX_BYTES = qsizetype { 64 } * 1024 * 1024;

    QByteArray contents(const QString& path)
    {
        QFile file { path };
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray { };
    }

} // namespace

GifLibrary::GifLibrary(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , images_ { MAX_BYTES }
{
    connect(&bridge_, &Bridge::gif_ready, this, [this](const QString& url, const QByteArray& image) {
        fetching_.remove(url);
        images_.insert(url, new QByteArray { image }, image.size());
        emit ready(url);
    });

    connect(&bridge_, &Bridge::gif_fetch_failed, this, [this](const QString& url, core::GifProblem problem) {
        fetching_.remove(url);
        emit failed(url, problem);
    });

    connect(&bridge_, &Bridge::linked_image_ready, this, [this](quint64 request, const QString& path) {
        if (QString url = linked_.take(request); !url.isEmpty()) {
            QByteArray image = contents(path);

            fetching_.remove(url);
            images_.insert(url, new QByteArray { image }, image.size());
            emit ready(url);
        }
    });

    connect(&bridge_, &Bridge::linked_image_failed, this, [this](quint64 request) { fetching_.remove(linked_.take(request)); });
}

QByteArray GifLibrary::image(const QString& url)
{
    if (const QByteArray* image = images_.object(url)) {
        return *image;
    }

    if (QString file = SavedGifs::instance().file_of(url); !file.isEmpty()) {
        return contents(file);
    }

    if (fetching_.contains(url)) {
        return { };
    }

    bool klipy = LinkedImages::on_klipy(url);
    quint64 request = klipy ? bridge_.fetch_gif(url) : bridge_.fetch_linked_image(url);

    if (request != 0) {
        fetching_.insert(url);

        if (!klipy) {
            linked_.insert(request, url);
        }
    }

    return { };
}

} // namespace binguschat::ui
