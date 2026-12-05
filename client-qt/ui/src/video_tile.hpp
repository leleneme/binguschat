// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/video.hpp>

#include <QRhiWidget>
#include <QVideoFrame>

#include <array>
#include <memory>

#include <rhi/qrhi.h>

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
    enum class Mode {
        I420,
        NV12,
        RGBA,
        YUYV,
        UYVY,
    };

    struct Plane {
        const void* data = nullptr;
        int stride = 0;
        QSize size;
        QRhiTexture::Format format = QRhiTexture::R8;
    };

    void upload(QRhiResourceUpdateBatch& batch);
    void upload_planes(QRhiResourceUpdateBatch& batch, Mode mode, const std::array<Plane, 3>& planes);

    std::shared_ptr<const core::VideoFrame> received_;
    QVideoFrame captured_;
    bool dirty_ = false;
    bool shown_ = false;
    bool mirrored_ = false;
    QColor background_ { 24, 24, 27 };

    Mode mode_ = Mode::I420;
    QSize frame_size_;
    int rotation_ = 0;

    QRhi* rhi_ = nullptr;
    std::unique_ptr<QRhiBuffer> vertices_;
    std::unique_ptr<QRhiBuffer> uniforms_;
    std::unique_ptr<QRhiSampler> sampler_;
    std::array<std::unique_ptr<QRhiTexture>, 3> textures_;
    std::unique_ptr<QRhiShaderResourceBindings> bindings_;
    std::unique_ptr<QRhiGraphicsPipeline> pipeline_;
    bool vertices_uploaded_ = false;
};

} // namespace binguschat::ui
