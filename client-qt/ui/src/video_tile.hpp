// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "video_renderer.hpp"

#include <QRhiWidget>

namespace binguschat::ui {

// Draws video frames on the GPU, fitted inside the widget without cropping.
class VideoTile : public QRhiWidget {
    Q_OBJECT

public:
    explicit VideoTile(QWidget* parent = nullptr);
    ~VideoTile() override;

    VideoTile(const VideoTile&) = delete;
    VideoTile& operator=(const VideoTile&) = delete;
    VideoTile(VideoTile&&) = delete;
    VideoTile& operator=(VideoTile&&) = delete;

    // A received frame. It is uploaded on the next paint and released then.
    void show_frame(std::shared_ptr<const core::VideoFrame> frame);

    // A captured frame, for the user's own camera.
    void show_frame(const QVideoFrame& frame);

    // Drawn like a mirror, as people expect to see themselves.
    void set_mirrored(bool mirrored);

    void set_background(const QColor& color);

protected:
    void initialize(QRhiCommandBuffer* buffer) override;
    void render(QRhiCommandBuffer* buffer) override;
    void releaseResources() override;

private:
    VideoRenderer renderer_;
    QColor background_ { 24, 24, 27 };
};

} // namespace binguschat::ui
