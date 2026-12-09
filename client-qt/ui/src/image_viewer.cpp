// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "image_viewer.hpp"

#include "attachment_previews.hpp"
#include "attachment_save.hpp"
#include "icons.hpp"
#include "quick.hpp"

#include <QApplication>
#include <QImageReader>
#include <QPainter>
#include <QQmlError>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>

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
        file = previews_->fetch(origin_, picture_.id);
    }

    if (!file.isEmpty()) {
        load(file);
        return;
    }

    if (previews_ == nullptr) {
        error_ = tr("The picture is not available.");
        return;
    }

    connect(previews_, &AttachmentPreviews::changed, this, [this] {
        if (file_.isEmpty()) {
            if (QString ready = previews_->file(origin_, picture_.id); !ready.isEmpty()) {
                load(ready);
            }
        }
    });

    connect(previews_, &AttachmentPreviews::failed, this, [this](const QString& failed_origin, const QString& id, const QString& message) {
        if (file_.isEmpty() && failed_origin == origin_ && id == picture_.id) {
            error_ = tr("Could not load the picture: %1").arg(message);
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
    error_ = tr("The picture could not be opened.");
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

ImageViewer::ImageViewer(AttachmentPreviews* previews, const QString& origin, ViewedPicture picture, QWidget* window)
    : QWidget { window }
    , view_ { new PictureView { previews, origin, std::move(picture), this } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    quick_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick_->setClearColor(Qt::transparent);
    quick_->setAttribute(Qt::WA_AlwaysStackOnTop);
    quick_->setFocusPolicy(Qt::StrongFocus);
    quick_->setInitialProperties({ { QStringLiteral("view"), QVariant::fromValue(view_) } });
    quick_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("ImageViewer"));

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    setFocusProxy(quick_);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    window->installEventFilter(this);

    connect(view_, &PictureView::save_requested, this, &ImageViewer::save);
    connect(view_, &PictureView::close_requested, this, &ImageViewer::dismiss);
    connect(view_, &PictureView::pointer_changed, this, &ImageViewer::update_cursor);
}

// The view goes before the picture it shows.
ImageViewer::~ImageViewer()
{
    delete quick_;
}

void ImageViewer::open()
{
    previous_focus_ = QApplication::focusWidget();

    setGeometry(parentWidget()->rect());
    raise();
    show();
    quick_->setFocus();
}

bool ImageViewer::loaded() const noexcept
{
    return view_->loaded();
}

bool ImageViewer::zoomed() const noexcept
{
    return view_->zoomed();
}

qreal ImageViewer::scale() const noexcept
{
    return view_->scale();
}

bool ImageViewer::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
    }

    return QWidget::eventFilter(watched, event);
}

// What the pointer is over is drawn by the platform, not by the QML: a magnifier needs a cursor of
// its own.
void ImageViewer::update_cursor()
{
    const QString& pointer = view_->pointer();

    if (pointer == QStringLiteral("drag")) {
        quick_->setCursor(Qt::ClosedHandCursor);
    } else if (pointer == QStringLiteral("zoom-in") || pointer == QStringLiteral("zoom-out")) {
        quick_->setCursor(zoom_cursor(pointer, devicePixelRatioF()));
    } else {
        quick_->unsetCursor();
    }
}

void ImageViewer::dismiss()
{
    if (std::exchange(closing_, true)) {
        return;
    }

    hide();

    if (previous_focus_ != nullptr) {
        previous_focus_->setFocus();
    }

    deleteLater();
}

void ImageViewer::save()
{
    SaveResult result = save_attachment(this, view_->file(), view_->filename());
    QString text = result.notice();

    quick_->setFocus();

    if (!text.isEmpty()) {
        view_->show_toast(text);
        emit notice(text);
    }
}

} // namespace binguschat::ui
