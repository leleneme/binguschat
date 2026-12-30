// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_capture.hpp"

#include <QImage>

#include <algorithm>
#include <optional>
#include <utility>

namespace binguschat::ui {

namespace {

    std::optional<core::PixelFormat> pixel_format(QVideoFrameFormat::PixelFormat format)
    {
        switch (format) {
        case QVideoFrameFormat::Format_YUV420P:
            return core::PixelFormat::I420;
        case QVideoFrameFormat::Format_NV12:
            return core::PixelFormat::NV12;
        case QVideoFrameFormat::Format_YUYV:
            return core::PixelFormat::YUY2;
        case QVideoFrameFormat::Format_UYVY:
            return core::PixelFormat::UYVY;
        case QVideoFrameFormat::Format_BGRA8888:
        case QVideoFrameFormat::Format_BGRX8888:
            return core::PixelFormat::BGRA;
        case QVideoFrameFormat::Format_RGBA8888:
        case QVideoFrameFormat::Format_RGBX8888:
            return core::PixelFormat::RGBA;
        default:
            return std::nullopt;
        }
    }

    void push(core::VideoInput& input, QVideoFrame frame)
    {
        std::optional<core::PixelFormat> format = pixel_format(frame.pixelFormat());

        if (!format || !frame.map(QVideoFrame::ReadOnly)) {
            return;
        }

        core::VideoFrameView view {
            .format = *format,
            .width = static_cast<std::uint32_t>(frame.width()),
            .height = static_cast<std::uint32_t>(frame.height()),
            .rotation = static_cast<int>(frame.rotation()),
        };

        for (int plane = 0; plane < std::min(frame.planeCount(), 3); ++plane) {
            auto index = static_cast<std::size_t>(plane);
            view.planes[index] = frame.bits(plane);
            view.strides[index] = frame.bytesPerLine(plane);
        }

        input.push(view);
        frame.unmap();
    }

} // namespace

VideoCapture::VideoCapture(std::shared_ptr<core::VideoInput> input, QObject* parent)
    : QObject { parent }
    , input_ { std::move(input) }
{
    session_.setVideoSink(&sink_);

    // Frames are pushed on the thread that delivers them; only the newest one crosses to the UI thread.
    connect(&sink_, &QVideoSink::videoFrameChanged, this, &VideoCapture::capture, Qt::DirectConnection);
}

VideoCapture::~VideoCapture()
{
    disconnect(&sink_, nullptr, this, nullptr);
    end();
}

QVideoFrame VideoCapture::frame()
{
    std::scoped_lock lock { mutex_ };
    pending_ = false;
    return frame_;
}

bool VideoCapture::sendable(QVideoFrameFormat::PixelFormat format)
{
    return pixel_format(format).has_value();
}

QMediaCaptureSession& VideoCapture::session() noexcept
{
    return session_;
}

void VideoCapture::begin()
{
    capturing_ = true;
}

void VideoCapture::end()
{
    capturing_ = false;
    sending_ = false;

    // A frame handled meanwhile is done, and no other starts, once this lock is taken.
    std::scoped_lock waiting { delivering_ };
    std::scoped_lock lock { mutex_ };
    frame_ = { };
    pending_ = false;
}

void VideoCapture::set_sending(bool sending)
{
    sending_ = sending;
}

void VideoCapture::capture(const QVideoFrame& frame)
{
    std::scoped_lock delivering { delivering_ };

    if (!frame.isValid() || !capturing_) {
        return;
    }

    // Formats the call cannot take, such as the JPEG many webcams send, are decoded once, upright, for
    // both the call and the user's own tile.
    QVideoFrame usable = frame;

    if (!pixel_format(frame.pixelFormat())) {
        QImage image = frame.toImage().convertToFormat(QImage::Format_RGBA8888);

        if (image.isNull()) {
            return;
        }

        usable = QVideoFrame { image };
    }

    if (sending_) {
        push(*input_, usable);
    }

    {
        std::scoped_lock lock { mutex_ };
        frame_ = std::move(usable);

        if (std::exchange(pending_, true)) {
            return;
        }
    }

    QMetaObject::invokeMethod(this, &VideoCapture::frame_changed, Qt::QueuedConnection);
}

} // namespace binguschat::ui
