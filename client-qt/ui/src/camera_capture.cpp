// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "camera_capture.hpp"

#include <QCamera>
#include <QCameraDevice>
#include <QCoreApplication>
#include <QImage>
#include <QPermissions>

#include <algorithm>
#include <optional>
#include <ranges>
#include <tuple>
#include <utility>

namespace binguschat::ui {

namespace {

    constexpr int MAX_WIDTH = 1280;
    constexpr int MAX_HEIGHT = 720;
    constexpr float WANTED_FPS = 24;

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

    // Smooth before sharp: a fast format at most 720p, the largest such, then one the call takes
    // without converting it first.
    QCameraFormat pick_format(const QCameraDevice& device)
    {
        auto score = [](const QCameraFormat& format) {
            QSize size = format.resolution();
            bool fits = size.width() <= MAX_WIDTH && size.height() <= MAX_HEIGHT;
            bool smooth = format.maxFrameRate() >= WANTED_FPS;
            bool direct = pixel_format(format.pixelFormat()).has_value();

            return std::tuple { fits, smooth, fits ? size.width() * size.height() : -size.width() * size.height(), direct };
        };

        QList<QCameraFormat> formats = device.videoFormats();

        if (formats.isEmpty()) {
            return { };
        }

        return *std::ranges::max_element(formats, { }, score);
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

CameraCapture::CameraCapture(std::shared_ptr<core::VideoInput> input, QObject* parent)
    : QObject { parent }
    , input_ { std::move(input) }
{
    session_.setVideoSink(&sink_);

    // Frames are pushed on the thread that delivers them; only the newest one crosses to the UI thread.
    connect(&sink_, &QVideoSink::videoFrameChanged, this, &CameraCapture::capture, Qt::DirectConnection);

    connect(&devices_, &QMediaDevices::videoInputsChanged, this, [this] {
        if (camera_ != nullptr && !QMediaDevices::videoInputs().contains(camera_->cameraDevice())) {
            fail(tr("The camera was disconnected."));
        }
    });
}

CameraCapture::~CameraCapture()
{
    disconnect(&sink_, nullptr, this, nullptr);
    stop();
}

void CameraCapture::start()
{
    if (wanted_) {
        return;
    }

    wanted_ = true;

    QCameraPermission permission;

    switch (qApp->checkPermission(permission)) {
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(permission, this, [this](const QPermission& answer) {
            if (!wanted_) {
                return;
            }

            if (answer.status() == Qt::PermissionStatus::Granted) {
                open();
            } else {
                fail(tr("Binguschat may not use the camera."));
            }
        });
        return;
    case Qt::PermissionStatus::Denied:
        fail(tr("Binguschat may not use the camera."));
        return;
    case Qt::PermissionStatus::Granted:
        break;
    }

    open();
}

void CameraCapture::open()
{
    QCameraDevice device = QMediaDevices::defaultVideoInput();

    if (device.isNull()) {
        fail(tr("No camera was found."));
        return;
    }

    camera_ = new QCamera { device, this };
    camera_->setCameraFormat(pick_format(device));

    connect(camera_, &QCamera::errorOccurred, this, [this](QCamera::Error error, const QString& message) {
        if (error != QCamera::NoError) {
            fail(message.isEmpty() ? tr("The camera failed.") : tr("The camera failed: %1").arg(message));
        }
    });

    session_.setCamera(camera_);
    capturing_ = true;
    camera_->start();
}

void CameraCapture::stop()
{
    wanted_ = false;
    capturing_ = false;
    session_.setCamera(nullptr);

    if (camera_ != nullptr) {
        camera_->stop();
        delete camera_;
    }

    // A frame handled meanwhile is done, and no other starts, once this lock is taken.
    std::scoped_lock waiting { delivering_ };
    std::scoped_lock lock { mutex_ };
    frame_ = { };
    pending_ = false;
}

QVideoFrame CameraCapture::frame()
{
    std::scoped_lock lock { mutex_ };
    pending_ = false;
    return frame_;
}

void CameraCapture::fail(const QString& message)
{
    if (!wanted_) {
        return;
    }

    stop();
    emit failed(message);
}

void CameraCapture::capture(const QVideoFrame& frame)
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

    push(*input_, usable);

    {
        std::scoped_lock lock { mutex_ };
        frame_ = usable;

        if (std::exchange(pending_, true)) {
            return;
        }
    }

    QMetaObject::invokeMethod(this, &CameraCapture::frame_changed, Qt::QueuedConnection);
}

} // namespace binguschat::ui
