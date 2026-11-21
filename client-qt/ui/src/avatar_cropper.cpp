// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "avatar_cropper.hpp"
#include "style.hpp"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    // Room around the frame, so what is cut away stays visible (dimmed).
    constexpr int MARGIN = 40;
    constexpr int DEFAULT_FRAME = 320;

    // The slider counts hundredths of zoom.
    constexpr int SLIDER_STEPS = 100;

    // Arrow keys move the picture this far; with Shift, further.
    constexpr double KEY_STEP = 4.0;
    constexpr double ZOOM_STEP = 1.15;

} // namespace

CropView::CropView(QImage image, QWidget* parent)
    : QWidget { parent }
    , image_ { std::move(image) }
{
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::OpenHandCursor);
    setMinimumSize(200, 200);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

double CropView::zoom() const noexcept
{
    return zoom_;
}

void CropView::set_zoom(double zoom)
{
    zoom = std::clamp(zoom, 1.0, MAX_ZOOM);

    if (zoom == zoom_) {
        return;
    }

    // Around the frame's middle: what is there stays there.
    offset_ *= zoom / zoom_;
    zoom_ = zoom;
    clamp();
    update();
    emit zoom_changed(zoom_);
}

QPointF CropView::offset() const noexcept
{
    return offset_;
}

void CropView::set_offset(QPointF offset)
{
    offset_ = offset;
    clamp();
    update();
}

QRectF CropView::frame() const
{
    double side = std::max(1, std::min(width(), height()) - 2 * MARGIN);
    return { (width() - side) / 2.0, (height() - side) / 2.0, side, side };
}

double CropView::scale() const
{
    return frame().width() / std::min(image_.width(), image_.height()) * zoom_;
}

QRect CropView::crop() const
{
    double s = scale();
    double side = frame().width() / s;
    QPointF middle { image_.width() / 2.0 - offset_.x() / s, image_.height() / 2.0 - offset_.y() / s };

    QRect rect { static_cast<int>(std::lround(middle.x() - side / 2)), static_cast<int>(std::lround(middle.y() - side / 2)),
        static_cast<int>(std::lround(side)), static_cast<int>(std::lround(side)) };

    // Rounding may push a pixel past the edge.
    rect.setWidth(std::min(rect.width(), std::min(image_.width(), image_.height())));
    rect.setHeight(rect.width());
    rect.moveLeft(std::clamp(rect.left(), 0, image_.width() - rect.width()));
    rect.moveTop(std::clamp(rect.top(), 0, image_.height() - rect.height()));
    return rect;
}

QSize CropView::sizeHint() const
{
    return { DEFAULT_FRAME + 2 * MARGIN, DEFAULT_FRAME + 2 * MARGIN };
}

void CropView::clamp()
{
    // The picture always covers the frame.
    double s = scale();
    double side = frame().width();
    double room_x = std::max(0.0, (image_.width() * s - side) / 2);
    double room_y = std::max(0.0, (image_.height() * s - side) / 2);

    offset_.setX(std::clamp(offset_.x(), -room_x, room_x));
    offset_.setY(std::clamp(offset_.y(), -room_y, room_y));
}

void CropView::paintEvent(QPaintEvent*)
{
    QPainter painter { this };
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.fillRect(rect(), palette().color(QPalette::Window).darker(160));

    QRectF box = frame();
    double s = scale();
    QSizeF shown { image_.width() * s, image_.height() * s };
    QPointF middle = box.center() + offset_;
    painter.drawImage(QRectF { middle - QPointF { shown.width() / 2, shown.height() / 2 }, shown }, image_);

    // Dim what is cut away; the frame has the avatar's shape.
    double radius = box.width() * 0.25;
    QPainterPath outside;
    outside.setFillRule(Qt::OddEvenFill);
    outside.addRect(QRectF { rect() });
    outside.addRoundedRect(box, radius, radius);
    painter.fillPath(outside, QColor { 0, 0, 0, 150 });

    painter.setPen(QPen { QColor { 255, 255, 255, 220 }, 2 });
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(box, radius, radius);
}

void CropView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        dragging_ = event->position();
        setCursor(Qt::ClosedHandCursor);
    }
}

void CropView::mouseMoveEvent(QMouseEvent* event)
{
    if (!dragging_) {
        return;
    }

    offset_ += event->position() - *dragging_;
    dragging_ = event->position();
    clamp();
    update();
}

void CropView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        dragging_.reset();
        setCursor(Qt::OpenHandCursor);
    }
}

void CropView::wheelEvent(QWheelEvent* event)
{
    double notches = event->angleDelta().y() / 120.0;

    if (notches != 0) {
        set_zoom(zoom_ * std::pow(ZOOM_STEP, notches));
    }

    event->accept();
}

void CropView::keyPressEvent(QKeyEvent* event)
{
    double step = (event->modifiers() & Qt::ShiftModifier) ? KEY_STEP * 5 : KEY_STEP;

    switch (event->key()) {
    case Qt::Key_Left:
        set_offset(offset_ + QPointF { step, 0 });
        break;
    case Qt::Key_Right:
        set_offset(offset_ - QPointF { step, 0 });
        break;
    case Qt::Key_Up:
        set_offset(offset_ + QPointF { 0, step });
        break;
    case Qt::Key_Down:
        set_offset(offset_ - QPointF { 0, step });
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        set_zoom(zoom_ * ZOOM_STEP);
        break;
    case Qt::Key_Minus:
        set_zoom(zoom_ / ZOOM_STEP);
        break;
    default:
        QWidget::keyPressEvent(event);
    }
}

void CropView::resizeEvent(QResizeEvent* event)
{
    // The offset is in view pixels: keep the same part of the picture in the frame.
    if (event->oldSize().isValid() && event->oldSize().width() > 0) {
        double before = std::max(1, std::min(event->oldSize().width(), event->oldSize().height()) - 2 * MARGIN);
        offset_ *= frame().width() / before;
    }

    clamp();
    QWidget::resizeEvent(event);
}

AvatarCropDialog::AvatarCropDialog(QImage image, QWidget* parent)
    : QDialog { parent }
    , image_ { std::move(image) }
{
    setWindowTitle(tr("Edit Image"));
    setObjectName("avatar_cropper");

    view_ = new CropView { image_, this };
    view_->setObjectName("crop_view");

    // Zoom: minus, the slider, plus.
    auto* smaller = new QLabel { QStringLiteral("−"), this };
    auto* larger = new QLabel { QStringLiteral("+"), this };
    QFont big = larger->font();
    big = scaled_font(big, 1.4);
    smaller->setFont(big);
    larger->setFont(big);

    zoom_ = new QSlider { Qt::Horizontal, this };
    zoom_->setObjectName("crop_zoom");
    zoom_->setRange(SLIDER_STEPS, static_cast<int>(CropView::MAX_ZOOM * SLIDER_STEPS));
    zoom_->setToolTip(tr("Zoom"));

    auto* zoom_row = new QHBoxLayout;
    zoom_row->addWidget(smaller);
    zoom_row->addWidget(zoom_, 1);
    zoom_row->addWidget(larger);

    auto* hint = new QLabel { tr("Drag to move the picture; scroll or use the slider to zoom."), this };
    hint->setForegroundRole(QPalette::PlaceholderText);

    auto* buttons = new QDialogButtonBox { QDialogButtonBox::Cancel, this };
    QPushButton* apply = buttons->addButton(tr("Apply"), QDialogButtonBox::AcceptRole);
    apply->setObjectName("crop_apply");
    apply->setDefault(true);

    auto* layout = new QVBoxLayout { this };
    layout->addWidget(view_, 1);
    layout->addLayout(zoom_row);
    layout->addWidget(hint);
    layout->addWidget(buttons);

    connect(zoom_, &QSlider::valueChanged, this, [this](int value) { view_->set_zoom(static_cast<double>(value) / SLIDER_STEPS); });

    connect(view_, &CropView::zoom_changed, this, [this](double zoom) {
        QSignalBlocker blocker { zoom_ };
        zoom_->setValue(static_cast<int>(std::lround(zoom * SLIDER_STEPS)));
    });

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    view_->setFocus();
}

CropView* AvatarCropDialog::view() const noexcept
{
    return view_;
}

QImage AvatarCropDialog::cropped() const
{
    return image_.copy(view_->crop());
}

} // namespace binguschat::ui
