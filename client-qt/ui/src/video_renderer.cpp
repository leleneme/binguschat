// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_renderer.hpp"

#include <QFile>
#include <QImage>
#include <QMatrix4x4>

#include <rhi/qshader.h>

#include <cstring>

namespace binguschat::ui {

namespace {

    // Position, then texture coordinate, for a strip of two triangles over the whole target.
    constexpr std::array<float, 16> QUAD {
        -1, -1, 0, 1,
        1, -1, 1, 1,
        -1, 1, 0, 0,
        1, 1, 1, 0,
    };

    constexpr quint32 UNIFORM_SIZE = 112;

    // Taller pictures are HD, by the rule Qt has for its own conversions.
    constexpr int MAX_SD_HEIGHT = 576;

    QShader load_shader(const QString& name)
    {
        QFile file { name };
        return file.open(QIODevice::ReadOnly) ? QShader::fromSerialized(file.readAll()) : QShader { };
    }

    QSize half(QSize size)
    {
        return { (size.width() + 1) / 2, (size.height() + 1) / 2 };
    }

    // A video file's own turn is in its format; the frame has what was added since.
    int turn_of(const QVideoFrame& frame)
    {
        return (static_cast<int>(frame.surfaceFormat().rotation()) + static_cast<int>(frame.rotation())) % 360;
    }

} // namespace

void VideoRenderer::set_frame(std::shared_ptr<const core::VideoFrame> frame)
{
    received_ = std::move(frame);
    captured_ = { };
    dirty_ = received_ != nullptr;
}

void VideoRenderer::set_frame(const QVideoFrame& frame)
{
    captured_ = frame;
    received_.reset();
    dirty_ = captured_.isValid();
}

void VideoRenderer::initialize(QRhi* rhi, QRhiRenderPassDescriptor* pass)
{
    if (rhi_ != rhi) {
        release();
        rhi_ = rhi;
    }

    if (pipeline_) {
        return;
    }

    vertices_.reset(rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(QUAD)));
    vertices_->create();
    vertices_uploaded_ = false;

    uniforms_.reset(rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, UNIFORM_SIZE));
    uniforms_->create();

    sampler_.reset(rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, QRhiSampler::ClampToEdge,
        QRhiSampler::ClampToEdge));
    sampler_->create();

    // Placeholders until the first frame, so the bindings are complete.
    for (auto& texture : textures_) {
        texture.reset(rhi_->newTexture(QRhiTexture::RGBA8, QSize { 1, 1 }));
        texture->create();
    }

    bindings_.reset(rhi_->newShaderResourceBindings());
    bind();
    bindings_->create();

    pipeline_.reset(rhi_->newGraphicsPipeline());
    pipeline_->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    pipeline_->setShaderStages({
        { QRhiShaderStage::Vertex, load_shader(QStringLiteral(":/shaders/video.vert.qsb")) },
        { QRhiShaderStage::Fragment, load_shader(QStringLiteral(":/shaders/video.frag.qsb")) },
    });

    QRhiVertexInputLayout layout;
    layout.setBindings({ { 4 * sizeof(float) } });
    layout.setAttributes({
        { 0, 0, QRhiVertexInputAttribute::Float2, 0 },
        { 0, 1, QRhiVertexInputAttribute::Float2, 2 * sizeof(float) },
    });

    pipeline_->setVertexInputLayout(layout);
    pipeline_->setShaderResourceBindings(bindings_.get());
    pipeline_->setRenderPassDescriptor(pass);
    pipeline_->create();

    // What was shown is gone with the old textures until the next frame.
    shown_ = false;
}

void VideoRenderer::render(QRhiCommandBuffer* buffer, QRhiRenderTarget* render_target, const QColor& background)
{
    QRhiResourceUpdateBatch* batch = rhi_->nextResourceUpdateBatch();

    if (!vertices_uploaded_) {
        batch->uploadStaticBuffer(vertices_.get(), QUAD.data());
        vertices_uploaded_ = true;
    }

    if (dirty_) {
        upload(*batch);
    }

    QSize target = render_target->pixelSize();

    if (shown_ && !target.isEmpty() && !frame_size_.isEmpty()) {
        int turns = rotation_ / 90 % 4;
        QSizeF frame = turns % 2 == 1 ? QSizeF { frame_size_.transposed() } : QSizeF { frame_size_ };

        double frame_aspect = frame.width() / frame.height();
        double target_aspect = static_cast<double>(target.width()) / target.height();

        float scale_x = frame_aspect > target_aspect ? 1.0F : static_cast<float>(frame_aspect / target_aspect);
        float scale_y = frame_aspect > target_aspect ? static_cast<float>(target_aspect / frame_aspect) : 1.0F;

        // After the scale and the flags: padding, the picture's size in pixels, its corners, and its colors.
        std::array<float, 11> values {
            scale_x,
            scale_y,
            static_cast<float>(mode_),
            mirrored_ ? 1.0F : 0.0F,
            static_cast<float>(turns),
            0,
            scale_x * static_cast<float>(target.width()),
            scale_y * static_cast<float>(target.height()),
            corner_radius_,
            bt709_ ? 1.0F : 0.0F,
            full_range_ ? 1.0F : 0.0F,
        };

        QMatrix4x4 clip = rhi_->clipSpaceCorrMatrix();
        batch->updateDynamicBuffer(uniforms_.get(), 0, 64, clip.constData());
        batch->updateDynamicBuffer(uniforms_.get(), 64, sizeof(values), values.data());
    }

    buffer->beginPass(render_target, background, { 1.0f, 0 }, batch);

    if (shown_) {
        buffer->setGraphicsPipeline(pipeline_.get());
        buffer->setViewport({ 0, 0, static_cast<float>(target.width()), static_cast<float>(target.height()) });
        buffer->setShaderResources(bindings_.get());

        const QRhiCommandBuffer::VertexInput input { vertices_.get(), 0 };
        buffer->setVertexInput(0, 1, &input);
        buffer->draw(4);
    }

    buffer->endPass();
}

void VideoRenderer::release()
{
    pipeline_.reset();
    bindings_.reset();

    for (auto& texture : textures_) {
        texture.reset();
    }

    sampler_.reset();
    uniforms_.reset();
    vertices_.reset();
    shown_ = false;
    dirty_ = received_ != nullptr || captured_.isValid();
}

void VideoRenderer::upload(QRhiResourceUpdateBatch& batch)
{
    dirty_ = false;

    if (received_) {
        const core::VideoFrame& frame = *received_;
        QSize size { static_cast<int>(frame.width()), static_cast<int>(frame.height()) };

        upload_planes(batch, Mode::I420,
            {
                Plane { frame.y().data, frame.y().stride, size, QRhiTexture::R8 },
                Plane { frame.u().data, frame.u().stride, half(size), QRhiTexture::R8 },
                Plane { frame.v().data, frame.v().stride, half(size), QRhiTexture::R8 },
            });

        rotation_ = frame.rotation();
        bt709_ = false;
        full_range_ = false;
        received_.reset();
        return;
    }

    QVideoFrame frame = std::exchange(captured_, { });
    QSize size = frame.size();
    QVideoFrameFormat::PixelFormat format = frame.pixelFormat();
    QVideoFrameFormat::ColorSpace colors = frame.surfaceFormat().colorSpace();
    bt709_ = colors == QVideoFrameFormat::ColorSpace_BT709 || (from_file_ && colors == QVideoFrameFormat::ColorSpace_Undefined && size.height() > MAX_SD_HEIGHT);
    full_range_ = frame.surfaceFormat().colorRange() == QVideoFrameFormat::ColorRange_Full;

    if ((format == QVideoFrameFormat::Format_YUV420P || format == QVideoFrameFormat::Format_NV12) && frame.map(QVideoFrame::ReadOnly)) {
        if (format == QVideoFrameFormat::Format_NV12) {
            upload_planes(batch, Mode::NV12,
                {
                    Plane { frame.bits(0), frame.bytesPerLine(0), size, QRhiTexture::R8 },
                    Plane { frame.bits(1), frame.bytesPerLine(1), half(size), QRhiTexture::RG8 },
                    Plane { },
                });
        } else {
            upload_planes(batch, Mode::I420,
                {
                    Plane { frame.bits(0), frame.bytesPerLine(0), size, QRhiTexture::R8 },
                    Plane { frame.bits(1), frame.bytesPerLine(1), half(size), QRhiTexture::R8 },
                    Plane { frame.bits(2), frame.bytesPerLine(2), half(size), QRhiTexture::R8 },
                });
        }

        rotation_ = turn_of(frame);
        frame.unmap();
        return;
    }

    bool packed = format == QVideoFrameFormat::Format_YUYV || format == QVideoFrameFormat::Format_UYVY;

    if (packed && frame.map(QVideoFrame::ReadOnly)) {
        Mode mode = format == QVideoFrameFormat::Format_YUYV ? Mode::YUYV : Mode::UYVY;

        upload_planes(batch, mode,
            {
                Plane { frame.bits(0), frame.bytesPerLine(0), size, QRhiTexture::RG8 },
                Plane { frame.bits(0), frame.bytesPerLine(0), QSize { (size.width() + 1) / 2, size.height() }, QRhiTexture::RGBA8 },
                Plane { },
            });

        rotation_ = turn_of(frame);
        frame.unmap();
        return;
    }

    bool rgba = format == QVideoFrameFormat::Format_RGBA8888 || format == QVideoFrameFormat::Format_RGBX8888;
    bool bgra = format == QVideoFrameFormat::Format_BGRA8888 || format == QVideoFrameFormat::Format_BGRX8888;

    if ((rgba || bgra) && frame.map(QVideoFrame::ReadOnly)) {
        upload_planes(batch, Mode::RGBA, { Plane { frame.bits(0), frame.bytesPerLine(0), size, rgba ? QRhiTexture::RGBA8 : QRhiTexture::BGRA8 }, Plane { }, Plane { } });
        rotation_ = turn_of(frame);
        frame.unmap();
        return;
    }

    // Other formats are converted, already turned upright.
    QImage image = frame.toImage().convertToFormat(QImage::Format_RGBA8888);

    if (image.isNull()) {
        return;
    }

    upload_planes(batch, Mode::RGBA, { Plane { image.constBits(), static_cast<int>(image.bytesPerLine()), image.size(), QRhiTexture::RGBA8 }, Plane { }, Plane { } });
    rotation_ = 0;
}

void VideoRenderer::upload_planes(QRhiResourceUpdateBatch& batch, Mode mode, const std::array<Plane, 3>& planes)
{
    bool rebind = false;

    for (std::size_t index = 0; index < planes.size(); ++index) {
        const Plane& plane = planes[index];
        QSize size = plane.data != nullptr ? plane.size : QSize { 1, 1 };
        QRhiTexture::Format format = plane.data != nullptr ? plane.format : QRhiTexture::RGBA8;

        if (textures_[index]->pixelSize() != size || textures_[index]->format() != format) {
            textures_[index].reset(rhi_->newTexture(format, size));
            textures_[index]->create();
            rebind = true;
        }

        if (plane.data == nullptr) {
            continue;
        }

        // The description copies the bytes, so the frame can go once this returns.
        QRhiTextureSubresourceUploadDescription description { plane.data, static_cast<quint32>(plane.stride * size.height()) };
        description.setDataStride(static_cast<quint32>(plane.stride));
        batch.uploadTexture(textures_[index].get(), QRhiTextureUploadEntry { 0, 0, description });
    }

    if (rebind) {
        bind();
        bindings_->create();
    }

    mode_ = mode;
    frame_size_ = planes[0].size;
    shown_ = true;
}

void VideoRenderer::bind()
{
    bindings_->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, uniforms_.get()),
        QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, textures_[0].get(), sampler_.get()),
        QRhiShaderResourceBinding::sampledTexture(2, QRhiShaderResourceBinding::FragmentStage, textures_[1].get(), sampler_.get()),
        QRhiShaderResourceBinding::sampledTexture(3, QRhiShaderResourceBinding::FragmentStage, textures_[2].get(), sampler_.get()),
    });
}

} // namespace binguschat::ui
