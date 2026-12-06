// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "sensitivity_slider.hpp"

#include "style.hpp"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr float MIN_DB = -100;
    constexpr float MAX_DB = 0;

    // The shown level falls this much per update at most, so it reads as a meter instead of flickering.
    constexpr float FALL_DB = 4;

    constexpr double TRACK_HEIGHT = 8;
    constexpr double THUMB_SIZE = 18;

    float clamp_db(float db)
    {
        return std::isfinite(db) ? std::clamp(db, MIN_DB, MAX_DB) : MIN_DB;
    }

} // namespace

SensitivitySlider::SensitivitySlider(QWidget* parent)
    : QWidget { parent }
{
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(tr("Input sensitivity"));
}

float SensitivitySlider::threshold() const noexcept
{
    return threshold_;
}

void SensitivitySlider::set_threshold(float threshold_db)
{
    threshold_ = clamp_db(threshold_db);
    update();
}

void SensitivitySlider::set_automatic(bool automatic)
{
    automatic_ = automatic;
    setFocusPolicy(automatic ? Qt::NoFocus : Qt::StrongFocus);
    setCursor(automatic ? Qt::ArrowCursor : Qt::PointingHandCursor);
    update();
}

void SensitivitySlider::set_level(float level_db, bool open)
{
    level_ = std::max(clamp_db(level_db), level_ - FALL_DB);
    open_ = open;
    update();
}

QSize SensitivitySlider::sizeHint() const
{
    return { 320, static_cast<int>(THUMB_SIZE) + 4 };
}

QSize SensitivitySlider::minimumSizeHint() const
{
    return { 120, static_cast<int>(THUMB_SIZE) + 4 };
}

QRectF SensitivitySlider::track() const
{
    double margin = THUMB_SIZE / 2;
    return { margin, (height() - TRACK_HEIGHT) / 2, width() - 2 * margin, TRACK_HEIGHT };
}

double SensitivitySlider::position(float db) const
{
    QRectF bar = track();
    return bar.left() + bar.width() * static_cast<double>((db - MIN_DB) / (MAX_DB - MIN_DB));
}

void SensitivitySlider::paintEvent(QPaintEvent*)
{
    QPainter painter { this };
    painter.setRenderHint(QPainter::Antialiasing);

    QRectF bar = track();
    double radius = TRACK_HEIGHT / 2;

    QPainterPath shape;
    shape.addRoundedRect(bar, radius, radius);

    QColor empty = palette().color(QPalette::Mid);
    empty.setAlphaF(0.35F);
    painter.fillPath(shape, empty);

    painter.save();
    painter.setClipPath(shape);

    double level = position(level_);

    if (automatic_) {
        painter.fillRect(QRectF { bar.left(), bar.top(), level - bar.left(), bar.height() }, open_ ? online_color() : caution_color());
    } else {
        double threshold = position(threshold_);
        double quiet_end = std::min(level, threshold);

        painter.fillRect(QRectF { bar.left(), bar.top(), quiet_end - bar.left(), bar.height() }, caution_color());

        if (level > threshold) {
            painter.fillRect(QRectF { threshold, bar.top(), level - threshold, bar.height() }, online_color());
        }
    }

    painter.restore();

    if (automatic_) {
        return;
    }

    QRectF thumb { position(threshold_) - THUMB_SIZE / 2, (height() - THUMB_SIZE) / 2, THUMB_SIZE, THUMB_SIZE };
    QColor face = isEnabled() ? QColor { Qt::white } : palette().color(QPalette::Button);
    QColor edge = hasFocus() ? control_colors().accent : palette().color(QPalette::Mid);

    painter.setPen(QPen { edge, hasFocus() ? 2.0 : 1.0 });
    painter.setBrush(face);
    painter.drawEllipse(thumb.adjusted(1, 1, -1, -1));
}

void SensitivitySlider::mousePressEvent(QMouseEvent* event)
{
    if (automatic_ || event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    drag_to(event->position().x());
}

void SensitivitySlider::mouseMoveEvent(QMouseEvent* event)
{
    if (automatic_ || !(event->buttons() & Qt::LeftButton)) {
        QWidget::mouseMoveEvent(event);
        return;
    }

    drag_to(event->position().x());
}

void SensitivitySlider::keyPressEvent(QKeyEvent* event)
{
    if (automatic_) {
        QWidget::keyPressEvent(event);
        return;
    }

    switch (event->key()) {
    case Qt::Key_Left:
    case Qt::Key_Down:
        change_threshold(threshold_ - 1);
        return;
    case Qt::Key_Right:
    case Qt::Key_Up:
        change_threshold(threshold_ + 1);
        return;
    case Qt::Key_PageDown:
        change_threshold(threshold_ - 10);
        return;
    case Qt::Key_PageUp:
        change_threshold(threshold_ + 10);
        return;
    case Qt::Key_Home:
        change_threshold(MIN_DB);
        return;
    case Qt::Key_End:
        change_threshold(MAX_DB);
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

void SensitivitySlider::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::EnabledChange) {
        update();
    }

    QWidget::changeEvent(event);
}

void SensitivitySlider::drag_to(double x)
{
    QRectF bar = track();
    double fraction = std::clamp((x - bar.left()) / bar.width(), 0.0, 1.0);
    change_threshold(std::round(MIN_DB + static_cast<float>(fraction) * (MAX_DB - MIN_DB)));
}

void SensitivitySlider::change_threshold(float threshold_db)
{
    float threshold = clamp_db(threshold_db);

    if (threshold == threshold_) {
        return;
    }

    threshold_ = threshold;
    setToolTip(tr("%1 dB").arg(static_cast<int>(threshold)));
    update();
    emit threshold_changed(threshold);
}

} // namespace binguschat::ui
