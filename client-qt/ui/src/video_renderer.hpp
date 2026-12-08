// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/video.hpp>

#include <QColor>
#include <QVideoFrame>

#include <array>
#include <memory>

#include <rhi/qrhi.h>

namespace binguschat::ui {

// Draws video frames with QRhi, fitted inside the target without cropping, for VideoTile and
// VideoItem.
class VideoRenderer {
public:
    VideoRenderer() = default;
    ~VideoRenderer() = default;

    VideoRenderer(const VideoRenderer&) = delete;
    VideoRenderer& operator=(const VideoRenderer&) = delete;
    VideoRenderer(VideoRenderer&&) = delete;
    VideoRenderer& operator=(VideoRenderer&&) = delete;

    // A received frame. It is uploaded on the next render and released then.
    void set_frame(std::shared_ptr<const core::VideoFrame> frame);

    // A captured frame, for the user's own camera or screen.
    void set_frame(const QVideoFrame& frame);

    void set_mirrored(bool mirrored) noexcept { mirrored_ = mirrored; }

    // The picture's corners are rounded by this many device pixels, and transparent outside.
    void set_corner_radius(float radius) noexcept { corner_radius_ = radius; }

    // Whether a frame has been uploaded and is drawn.
    [[nodiscard]] bool shown() const noexcept { return shown_; }

    void initialize(QRhi* rhi, QRhiRenderPassDescriptor* pass);
    void render(QRhiCommandBuffer* buffer, QRhiRenderTarget* target, const QColor& background);
    void release();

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
    void bind();

    std::shared_ptr<const core::VideoFrame> received_;
    QVideoFrame captured_;
    bool dirty_ = false;
    bool shown_ = false;
    bool mirrored_ = false;
    float corner_radius_ = 0;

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
