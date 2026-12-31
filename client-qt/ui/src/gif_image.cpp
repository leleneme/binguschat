// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "gif_image.hpp"

#include <QPainter>
#include <QPainterPath>

namespace binguschat::ui {

GifImage::GifImage(QQuickItem* parent)
    : QQuickPaintedItem { parent }
{
}

void GifImage::set_library(GifLibrary* library)
{
    if (library == library_) {
        return;
    }

    if (library_ != nullptr) {
        disconnect(library_, nullptr, this, nullptr);
    }

    library_ = library;

    if (library_ != nullptr) {
        connect(library_, &GifLibrary::ready, this, [this](const QString& url) {
            if (url == source_ && movie_ == nullptr) {
                load();
            }
        });
    }

    emit library_changed();
    load();
}

void GifImage::set_source(const QString& source)
{
    if (source != source_) {
        source_ = source;
        emit source_changed();
        load();
    }
}

void GifImage::set_radius(qreal radius)
{
    if (!qFuzzyCompare(radius, radius_)) {
        radius_ = radius;
        emit radius_changed();
        update();
    }
}

void GifImage::componentComplete()
{
    QQuickPaintedItem::componentComplete();
    load();
}

void GifImage::itemChange(ItemChange change, const ItemChangeData& value)
{
    if (change == ItemVisibleHasChanged && movie_ != nullptr) {
        movie_->setPaused(!value.boolValue);
    }

    QQuickPaintedItem::itemChange(change, value);
}

void GifImage::load()
{
    if (!isComponentComplete()) {
        return;
    }

    movie_.reset();
    file_.close();
    update();

    QByteArray image = library_ != nullptr && !source_.isEmpty() ? library_->image(source_) : QByteArray { };

    if (image.isEmpty()) {
        return;
    }

    file_.setData(image);
    file_.open(QIODevice::ReadOnly);

    movie_ = std::make_unique<QMovie>(&file_);
    connect(movie_.get(), &QMovie::frameChanged, this, [this] { update(); });
    movie_->start();
    movie_->setPaused(!isVisible());
}

void GifImage::paint(QPainter* painter)
{
    if (movie_ == nullptr) {
        return;
    }

    QPixmap frame = movie_->currentPixmap();

    if (frame.isNull()) {
        return;
    }

    QRectF area = boundingRect();
    QSizeF part = area.size().scaled(frame.size(), Qt::KeepAspectRatio);
    QRectF source { QPointF { (frame.width() - part.width()) / 2, (frame.height() - part.height()) / 2 }, part };

    QPainterPath corners;
    corners.addRoundedRect(area, radius_, radius_);

    painter->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    painter->setClipPath(corners);
    painter->drawPixmap(area, frame, source);
}

} // namespace binguschat::ui
