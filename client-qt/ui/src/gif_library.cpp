// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "gif_library.hpp"

#include "bridge.hpp"

namespace binguschat::ui {

namespace {

    constexpr qsizetype MAX_BYTES = qsizetype { 64 } * 1024 * 1024;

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
}

QByteArray GifLibrary::image(const QString& url)
{
    if (const QByteArray* image = images_.object(url)) {
        return *image;
    }

    if (!fetching_.contains(url) && bridge_.fetch_gif(url) != 0) {
        fetching_.insert(url);
    }

    return { };
}

} // namespace binguschat::ui
