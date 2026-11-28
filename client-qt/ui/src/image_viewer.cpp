// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "image_viewer.hpp"

#include "attachment_previews.hpp"
#include "attachment_save.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QImageReader>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QMovie>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <utility>

namespace binguschat::ui {

namespace {

    // Space kept free around a fitted picture; the toolbar sits in the top one.
    constexpr int MARGIN = 56;
    constexpr int EDGE = 16;
    constexpr int BUTTON = 32;
    constexpr int GAP = 8;

    // A press that moves less than this is a click.
    constexpr int CLICK_SLOP = 4;
    constexpr int TOAST_MS = 4000;
    constexpr qreal WHEEL_PAN = 0.5;

    constexpr QSize LOADING_SIZE { 400, 300 };

    // The backdrop and the controls on it are dark in both themes.
    const QColor BACKDROP { 0, 0, 0, 217 };
    const QColor CONTROL { 0, 0, 0, 140 };
    const QColor CONTROL_HOVER { 255, 255, 255, 46 };
    const QColor LIGHT { 255, 255, 255 };
    const QColor LIGHT_DIM { 255, 255, 255, 204 };
    const QColor MUTED { 255, 255, 255, 178 };

} // namespace

class ViewerButton : public QToolButton {
public:
    ViewerButton(const QString& icon, const QString& tooltip, QWidget* parent)
        : QToolButton { parent }
        , icon_ { icon }
    {
        setToolTip(tooltip);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::ArrowCursor);
        setFixedSize(BUTTON, BUTTON);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter { this };
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(underMouse() ? CONTROL_HOVER : CONTROL);
        painter.drawRoundedRect(QRectF { rect() }, 8, 8);

        const QColor& color = underMouse() ? LIGHT : LIGHT_DIM;
        constexpr int SIDE = 18;
        painter.drawPixmap((width() - SIDE) / 2, (height() - SIDE) / 2, feather_pixmap(icon_, SIDE, color, devicePixelRatioF()));
    }

private:
    QString icon_;
};

ImageViewer::ImageViewer(AttachmentPreviews* previews, const QString& origin, ViewedPicture picture, QWidget* window)
    : QWidget { window }
    , previews_ { previews }
    , origin_ { origin }
    , picture_ { std::move(picture) }
    , download_ { new ViewerButton { QStringLiteral("download"), tr("Download"), this } }
    , close_ { new ViewerButton { QStringLiteral("x"), tr("Close (Esc)"), this } }
    , toast_timer_ { new QTimer { this } }
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    window->installEventFilter(this);

    download_->setEnabled(false);
    connect(download_, &QToolButton::clicked, this, &ImageViewer::save);
    connect(close_, &QToolButton::clicked, this, &ImageViewer::dismiss);

    toast_timer_->setSingleShot(true);
    toast_timer_->setInterval(TOAST_MS);
    connect(toast_timer_, &QTimer::timeout, this, [this] {
        toast_.clear();
        update();
    });

    QString file = picture_.file;

    if (file.isEmpty() && previews_ != nullptr) {
        file = previews_->fetch(origin_, picture_.id);
    }

    if (!file.isEmpty()) {
        load(file);
    } else if (previews_ == nullptr) {
        error_ = tr("The picture is not available.");
    } else {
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
                update();
            }
        });
    }
}

void ImageViewer::open()
{
    previous_focus_ = QApplication::focusWidget();

    setGeometry(parentWidget()->rect());
    raise();
    show();
    setFocus();
}

bool ImageViewer::loaded() const noexcept
{
    return movie_ != nullptr || !image_.isNull();
}

bool ImageViewer::zoomed() const noexcept
{
    return zoomed_;
}

qreal ImageViewer::scale() const noexcept
{
    return scale_;
}

void ImageViewer::load(const QString& file)
{
    file_ = file;
    error_.clear();

    QImageReader reader { file };
    reader.setAutoTransform(true);

    if (reader.supportsAnimation() && reader.imageCount() != 1) {
        movie_ = new QMovie { file, { }, this };

        if (movie_->isValid()) {
            movie_->jumpToFrame(0);
            movie_size_ = movie_->currentImage().size();

            connect(movie_, &QMovie::frameChanged, this, qOverload<>(&QWidget::update));
            movie_->start();
        } else {
            delete movie_;
            movie_ = nullptr;
        }
    }

    if (movie_ == nullptr) {
        image_ = reader.read();
    }

    if (!loaded() || image_size().isEmpty()) {
        image_ = { };
        error_ = tr("The picture could not be opened.");
    }

    download_->setEnabled(true);

    if (loaded()) {
        fit();
    }

    update();
}

QSizeF ImageViewer::image_size() const
{
    return movie_ != nullptr ? QSizeF { movie_size_ } : QSizeF { image_.size() };
}

QRectF ImageViewer::image_rect() const
{
    return { offset_, image_size() * scale_ };
}

QRectF ImageViewer::loading_rect() const
{
    QSize shown = picture_.size.isValid() ? picture_.size : LOADING_SIZE;
    QSize limit = (size() - QSize { MARGIN * 2, MARGIN * 2 }).expandedTo({ 1, 1 });

    if (shown.width() > limit.width() || shown.height() > limit.height()) {
        shown = shown.scaled(limit, Qt::KeepAspectRatio);
    }

    QRectF box { QPointF { }, QSizeF { shown } };
    box.moveCenter(QRectF { rect() }.center());
    return box;
}

qreal ImageViewer::fit_scale() const
{
    QSizeF image = image_size();
    QSizeF area = QSizeF { size() } - QSizeF { MARGIN * 2, MARGIN * 2 };

    if (image.isEmpty() || area.width() <= 0 || area.height() <= 0) {
        return 1;
    }

    return std::min({ 1.0, area.width() / image.width(), area.height() / image.height() });
}

void ImageViewer::fit()
{
    scale_ = fit_scale();
    zoomed_ = false;

    qreal ratio = devicePixelRatioF();
    QPointF corner = QRectF { rect() }.center() - QPointF { image_size().width(), image_size().height() } * scale_ / 2;
    offset_ = { std::round(corner.x() * ratio) / ratio, std::round(corner.y() * ratio) / ratio };
}

void ImageViewer::clamp()
{
    QSizeF shown = image_size() * scale_;

    auto place = [](qreal offset, qreal image, qreal extent) {
        return image <= extent ? (extent - image) / 2 : std::clamp(offset, extent - image, 0.0);
    };

    offset_ = { place(offset_.x(), shown.width(), width()), place(offset_.y(), shown.height(), height()) };
}

void ImageViewer::toggle_zoom(QPointF at)
{
    if (zoomed_) {
        fit();
        return;
    }

    // Actual size, or twice that for a picture already shown whole at actual size.
    qreal target = fit_scale() >= 1 ? 2.0 : 1.0;
    QPointF under = (at - offset_) / scale_;

    scale_ = target;
    zoomed_ = true;
    offset_ = at - under * scale_;
    clamp();
}

const QPixmap& ImageViewer::fitted()
{
    qreal ratio = devicePixelRatioF();
    QSize pixels = (image_size() * scale_ * ratio).toSize().expandedTo({ 1, 1 });

    if (fitted_.size() != pixels) {
        fitted_ = QPixmap::fromImage(image_.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        fitted_.setDevicePixelRatio(ratio);
    }

    return fitted_;
}

QCursor ImageViewer::zoom_cursor(const QString& icon) const
{
    qreal ratio = devicePixelRatioF();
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

    painter.drawPixmap(at, at, feather_pixmap(icon, ICON, LIGHT, ratio));
    painter.end();

    return QCursor { pixmap, SIDE / 2 - 2, SIDE / 2 - 2 };
}

void ImageViewer::update_cursor(QPoint point)
{
    if (pressed_ && dragged_) {
        setCursor(Qt::ClosedHandCursor);
    } else if (loaded() && image_rect().contains(point)) {
        setCursor(zoom_cursor(zoomed_ ? QStringLiteral("zoom-out") : QStringLiteral("zoom-in")));
    } else {
        unsetCursor();
    }
}

void ImageViewer::paintEvent(QPaintEvent*)
{
    QPainter painter { this };
    painter.fillRect(rect(), BACKDROP);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    if (loaded()) {
        QRectF target = image_rect();

        if (movie_ != nullptr) {
            painter.drawPixmap(target, movie_->currentPixmap(), QRectF { QPointF { }, QSizeF { movie_size_ } });
        } else if (!zoomed_) {
            painter.drawPixmap(target.topLeft(), fitted());
        } else {
            painter.drawImage(target, image_);
        }
    } else {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor { 255, 255, 255, 26 });

        QRectF box = loading_rect();
        painter.drawRoundedRect(box, 6, 6);

        painter.setPen(MUTED);
        painter.drawText(box.adjusted(16, 0, -16, 0), Qt::AlignCenter | Qt::TextWordWrap, error_.isEmpty() ? tr("Loading…") : error_);
    }

    if (!picture_.caption.isEmpty()) {
        painter.setPen(MUTED);

        QRect area { EDGE, EDGE, download_->x() - EDGE * 2, BUTTON };
        painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(picture_.caption, Qt::ElideRight, area.width()));
    }

    if (!toast_.isEmpty()) {
        QRect text = painter.fontMetrics().boundingRect(toast_).adjusted(-14, -8, 14, 8);
        text.moveCenter({ width() / 2, height() - EDGE - text.height() / 2 - 8 });

        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(CONTROL);
        painter.drawRoundedRect(text, 8, 8);
        painter.setPen(LIGHT);
        painter.drawText(text, Qt::AlignCenter, toast_);
    }
}

void ImageViewer::resizeEvent(QResizeEvent*)
{
    close_->move(width() - EDGE - BUTTON, EDGE);
    download_->move(close_->x() - GAP - BUTTON, EDGE);

    if (!loaded()) {
        return;
    }

    if (zoomed_) {
        clamp();
    } else {
        fit();
    }
}

void ImageViewer::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }

    pressed_ = true;
    dragged_ = false;
    press_point_ = event->position().toPoint();
    press_offset_ = offset_;

    QRectF shown = loaded() ? image_rect() : loading_rect();
    on_picture_ = shown.contains(event->position());
}

void ImageViewer::mouseMoveEvent(QMouseEvent* event)
{
    QPoint point = event->position().toPoint();

    if (pressed_ && zoomed_) {
        QPoint moved = point - press_point_;

        if (dragged_ || moved.manhattanLength() >= CLICK_SLOP) {
            dragged_ = true;
            offset_ = press_offset_ + moved;
            clamp();
            update();
        }
    }

    update_cursor(point);
}

void ImageViewer::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !pressed_) {
        return;
    }

    pressed_ = false;
    bool dragged = std::exchange(dragged_, false);

    if (!dragged) {
        if (!on_picture_) {
            dismiss();
            return;
        }

        if (loaded()) {
            toggle_zoom(event->position());
            update();
        }
    }

    update_cursor(event->position().toPoint());
}

void ImageViewer::wheelEvent(QWheelEvent* event)
{
    if (zoomed_) {
        QPointF delta = event->pixelDelta().isNull() ? QPointF { event->angleDelta() } * WHEEL_PAN : QPointF { event->pixelDelta() };
        offset_ += delta;
        clamp();
        update();
    }

    event->accept();
}

void ImageViewer::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        dismiss();
        return;
    }

    QWidget::keyPressEvent(event);
}

bool ImageViewer::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
    }

    return QWidget::eventFilter(watched, event);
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
    SaveResult result = save_attachment(this, file_, picture_.filename);
    QString text = result.notice();

    setFocus();

    if (!text.isEmpty()) {
        show_toast(text);
        emit notice(text);
    }
}

void ImageViewer::show_toast(const QString& text)
{
    toast_ = text;
    toast_timer_->start();
    update();
}

} // namespace binguschat::ui
