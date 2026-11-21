// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QDialog>
#include <QImage>
#include <QPointF>
#include <QWidget>

#include <optional>

class QSlider;

namespace binguschat::ui {

// The picture under a fixed square frame, shaped like the avatar it becomes. Dragging (or the
// arrow keys) moves the picture, the wheel (or + and -) zooms it; it always covers the frame.
class CropView : public QWidget {
    Q_OBJECT

public:
    // Zoom 1 makes the picture's short side fill the frame; this is the most it can be enlarged.
    static constexpr double MAX_ZOOM = 5.0;

    explicit CropView(QImage image, QWidget* parent = nullptr);

    [[nodiscard]] double zoom() const noexcept;
    void set_zoom(double zoom);

    // How far the picture's middle is from the frame's middle, in view pixels.
    [[nodiscard]] QPointF offset() const noexcept;
    void set_offset(QPointF offset);

    // The part of the picture inside the frame, in the picture's own pixels.
    [[nodiscard]] QRect crop() const;

    // The frame, in view coordinates.
    [[nodiscard]] QRectF frame() const;

    [[nodiscard]] QSize sizeHint() const override;

signals:
    void zoom_changed(double zoom);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    // View pixels per picture pixel.
    [[nodiscard]] double scale() const;
    void clamp();

    QImage image_;
    double zoom_ = 1.0;
    QPointF offset_;
    std::optional<QPointF> dragging_;
};

// Edit Image: the crop view, a zoom slider, Cancel and Apply.
class AvatarCropDialog : public QDialog {
    Q_OBJECT

public:
    explicit AvatarCropDialog(QImage image, QWidget* parent = nullptr);

    [[nodiscard]] CropView* view() const noexcept;

    // The square the user chose, from the full-size picture.
    [[nodiscard]] QImage cropped() const;

private:
    QImage image_;
    CropView* view_ = nullptr;
    QSlider* zoom_ = nullptr;
};

} // namespace binguschat::ui
