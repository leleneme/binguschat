// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_item.hpp"

#include "video_renderer.hpp"

#include <QQuickWindow>

#include <cmath>

namespace binguschat::ui {

class VideoItemRenderer : public QQuickRhiItemRenderer {
protected:
    void synchronize(QQuickRhiItem* item) override
    {
        auto* video = static_cast<VideoItem*>(item);

        renderer_.set_from_file(video->from_file_);

        if (video->fresh_) {
            if (video->received_) {
                renderer_.set_frame(std::move(video->received_));
            } else {
                renderer_.set_frame(std::exchange(video->captured_, { }));
            }

            video->fresh_ = false;
        }

        qreal ratio = video->window() != nullptr ? video->window()->effectiveDevicePixelRatio() : 1;
        renderer_.set_mirrored(video->mirrored());
        renderer_.set_corner_radius(static_cast<float>(video->radius() * ratio));
    }

    void initialize(QRhiCommandBuffer*) override
    {
        renderer_.initialize(rhi(), renderTarget()->renderPassDescriptor());
    }

    void render(QRhiCommandBuffer* buffer) override
    {
        renderer_.render(buffer, renderTarget(), Qt::transparent);
    }

private:
    VideoRenderer renderer_;
};

VideoItem::VideoItem(QQuickItem* parent)
    : QQuickRhiItem { parent }
{
    setAlphaBlending(true);
}

void VideoItem::show_frame(std::shared_ptr<const core::VideoFrame> frame)
{
    received_ = std::move(frame);
    captured_ = { };
    fresh_ = received_ != nullptr;
    update();
}

void VideoItem::show_frame(const QVideoFrame& frame)
{
    captured_ = frame;
    received_.reset();
    fresh_ = captured_.isValid();
    update();
}

void VideoItem::set_mirrored(bool mirrored)
{
    if (mirrored_ != mirrored) {
        mirrored_ = mirrored;
        emit mirrored_changed();
        update();
    }
}

void VideoItem::set_radius(qreal radius)
{
    if (std::abs(radius_ - radius) > 0.001) {
        radius_ = radius;
        emit radius_changed();
        update();
    }
}

QQuickRhiItemRenderer* VideoItem::createRenderer()
{
    return new VideoItemRenderer;
}

} // namespace binguschat::ui
