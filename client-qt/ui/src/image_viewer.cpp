// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "image_viewer.hpp"

#include "attachment_previews.hpp"
#include "icons.hpp"

#include <QImageReader>
#include <QPainter>
#include <QQuickItem>
#include <QQuickWindow>
#include <QUrl>

#include <utility>

namespace binguschat::ui {

namespace {

    constexpr int TOAST_MS = 4000;

    // A light magnifier with a dark outline, readable on any picture.
    QCursor zoom_cursor(const QString& icon, qreal ratio)
    {
        constexpr int SIDE = 24;
        constexpr int ICON = 20;

        QPixmap pixmap { QSize { SIDE, SIDE } * ratio };
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(Qt::transparent);

        QPainter painter { &pixmap };
        QPixmap outline = feather_pixmap(icon, ICON, Qt::black, ratio);
        int at = (SIDE - ICON) / 2;

        for (QPoint step : { QPoint { -1, 0 }, QPoint { 1, 0 }, QPoint { 0, -1 }, QPoint { 0, 1 } }) {
            painter.drawPixmap(QPoint { at, at } + step, outline);
        }

        painter.drawPixmap(at, at, feather_pixmap(icon, ICON, Qt::white, ratio));
        painter.end();

        return QCursor { pixmap, SIDE / 2 - 2, SIDE / 2 - 2 };
    }

} // namespace

PictureView::PictureView(AttachmentPreviews* previews, const QString& origin, ViewedPicture picture, QObject* parent)
    : QObject { parent }
    , previews_ { previews }
    , origin_ { origin }
    , picture_ { std::move(picture) }
{
    toast_timer_.setSingleShot(true);
    toast_timer_.setInterval(TOAST_MS);

    connect(&toast_timer_, &QTimer::timeout, this, [this] {
        toast_.clear();
        emit toast_changed();
    });

    QString file = picture_.file;

    if (file.isEmpty() && previews_ != nullptr) {
        file = previews_->fetch(origin_, picture_.id, picture_.hash);
    }

    if (!file.isEmpty()) {
        load(file);
        return;
    }

    if (previews_ == nullptr) {
        error_ = qtTrId("image.picture_not_available");
        return;
    }

    connect(previews_, &AttachmentPreviews::changed, this, [this] {
        if (file_.isEmpty()) {
            if (QString ready = previews_->file(origin_, picture_.id, picture_.hash); !ready.isEmpty()) {
                load(ready);
            }
        }
    });

    connect(previews_, &AttachmentPreviews::failed, this, [this](const QString& failed_origin, const QString& id, const QString& message) {
        if (file_.isEmpty() && failed_origin == origin_ && id == picture_.id) {
            error_ = qtTrId("image.could_not_load_picture").arg(message);
            emit changed();
        }
    });
}

QString PictureView::source() const
{
    return file_.isEmpty() || !error_.isEmpty() ? QString { } : QUrl::fromLocalFile(file_).toString();
}

void PictureView::load(const QString& file)
{
    QImageReader reader { file };
    file_ = file;
    animated_ = reader.supportsAnimation() && reader.imageCount() != 1;
    error_.clear();
    emit changed();
}

void PictureView::failed()
{
    error_ = qtTrId("image.picture_could_not_opened");
    emit changed();
}

void PictureView::show_toast(const QString& text)
{
    toast_ = text;
    toast_timer_.start();
    emit toast_changed();
}

void PictureView::save()
{
    emit save_requested();
}

void PictureView::close()
{
    emit close_requested();
}

void PictureView::watch_cursor(QQuickItem* item)
{
    cursor_item_ = item;

    // What the pointer is over is drawn by the platform, not by the QML: a magnifier needs a cursor
    // of its own.
    connect(this, &PictureView::pointer_changed, item, [this] {
        if (cursor_item_ == nullptr) {
            return;
        }

        if (pointer_ == QStringLiteral("drag")) {
            cursor_item_->setCursor(Qt::ClosedHandCursor);
        } else if (pointer_ == QStringLiteral("zoom-in") || pointer_ == QStringLiteral("zoom-out")) {
            qreal ratio = cursor_item_->window() != nullptr ? cursor_item_->window()->devicePixelRatio() : 1;
            cursor_item_->setCursor(zoom_cursor(pointer_, ratio));
        } else {
            cursor_item_->unsetCursor();
        }
    });
}

} // namespace binguschat::ui
