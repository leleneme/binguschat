// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QImage>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QWidget>

class QMovie;
class QTimer;

namespace binguschat::ui {

class AttachmentPreviews;
class ViewerButton;

struct ViewedPicture {
    QString id;
    QString filename;

    // The file when it is already on this device, as for an unsent picture.
    QString file;

    // The size in pixels the guild reported, for the space shown while it downloads.
    QSize size;

    // Who sent it and when.
    QString caption;
};

// A picture shown over the whole window on a dark backdrop: fitted, or at actual size by a click,
// panned by dragging. Escape, the close button or a click outside the picture closes it.
class ImageViewer : public QWidget {
    Q_OBJECT

public:
    ImageViewer(AttachmentPreviews* previews, const QString& origin, ViewedPicture picture, QWidget* window);

    // Shows it over its window and takes the keyboard focus.
    void open();

    [[nodiscard]] bool loaded() const noexcept;
    [[nodiscard]] bool zoomed() const noexcept;
    [[nodiscard]] qreal scale() const noexcept;

signals:
    void notice(const QString& message);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void load(const QString& file);
    void dismiss();
    void save();
    void show_toast(const QString& text);

    [[nodiscard]] QSizeF image_size() const;
    [[nodiscard]] QRectF image_rect() const;
    [[nodiscard]] QRectF loading_rect() const;
    [[nodiscard]] qreal fit_scale() const;
    void fit();
    void clamp();
    void toggle_zoom(QPointF at);
    void update_cursor(QPoint point);
    [[nodiscard]] QCursor zoom_cursor(const QString& icon) const;
    [[nodiscard]] const QPixmap& fitted();

    QPointer<AttachmentPreviews> previews_;
    QString origin_;
    ViewedPicture picture_;

    QString file_;
    QString error_;
    QImage image_;
    QMovie* movie_ = nullptr;
    QSize movie_size_;
    QPixmap fitted_;

    qreal scale_ = 1;
    QPointF offset_;
    bool zoomed_ = false;

    bool pressed_ = false;
    bool dragged_ = false;
    bool on_picture_ = false;
    QPoint press_point_;
    QPointF press_offset_;

    QPointer<QWidget> previous_focus_;
    bool closing_ = false;

    ViewerButton* download_ = nullptr;
    ViewerButton* close_ = nullptr;
    QString toast_;
    QTimer* toast_timer_ = nullptr;
};

} // namespace binguschat::ui
