// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/video.hpp>

#include <QQuickRhiItem>
#include <QVideoFrame>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace binguschat::ui {

// Video frames drawn on the GPU for Qt Quick, fitted inside the item without cropping, with rounded
// corners and nothing drawn around the picture.
class VideoItem : public QQuickRhiItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool mirrored READ mirrored WRITE set_mirrored NOTIFY mirrored_changed)
    Q_PROPERTY(qreal radius READ radius WRITE set_radius NOTIFY radius_changed)

public:
    explicit VideoItem(QQuickItem* parent = nullptr);

    void show_frame(std::shared_ptr<const core::VideoFrame> frame);
    void show_frame(const QVideoFrame& frame);

    [[nodiscard]] bool mirrored() const noexcept { return mirrored_; }
    void set_mirrored(bool mirrored);

    [[nodiscard]] qreal radius() const noexcept { return radius_; }
    void set_radius(qreal radius);

    // See VideoRenderer. Set before the first frame.
    void set_from_file(bool from_file) noexcept { from_file_ = from_file; }

signals:
    void mirrored_changed();
    void radius_changed();

protected:
    QQuickRhiItemRenderer* createRenderer() override;

private:
    friend class VideoItemRenderer;

    std::shared_ptr<const core::VideoFrame> received_;
    QVideoFrame captured_;
    bool fresh_ = false;
    bool mirrored_ = false;
    qreal radius_ = 0;
    bool from_file_ = false;
};

} // namespace binguschat::ui
