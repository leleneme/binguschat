// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "camera_capture.hpp"

#include <QCamera>
#include <QCameraDevice>
#include <QCoreApplication>
#include <QPermissions>

#include <algorithm>
#include <ranges>
#include <tuple>
#include <utility>

namespace binguschat::ui {

namespace {

    constexpr int MAX_WIDTH = 1280;
    constexpr int MAX_HEIGHT = 720;
    constexpr float WANTED_FPS = 24;

    // Smooth before sharp: a fast format at most 720p, the largest such, then one the call takes
    // without converting it first.
    QCameraFormat pick_format(const QCameraDevice& device)
    {
        auto score = [](const QCameraFormat& format) {
            QSize size = format.resolution();
            bool fits = size.width() <= MAX_WIDTH && size.height() <= MAX_HEIGHT;
            bool smooth = format.maxFrameRate() >= WANTED_FPS;
            bool direct = VideoCapture::sendable(format.pixelFormat());

            return std::tuple { fits, smooth, fits ? size.width() * size.height() : -size.width() * size.height(), direct };
        };

        QList<QCameraFormat> formats = device.videoFormats();

        if (formats.isEmpty()) {
            return { };
        }

        return *std::ranges::max_element(formats, { }, score);
    }

} // namespace

CameraCapture::CameraCapture(std::shared_ptr<core::VideoInput> input, QObject* parent)
    : VideoCapture { std::move(input), parent }
{
    connect(&devices_, &QMediaDevices::videoInputsChanged, this, [this] {
        if (camera_ != nullptr && !QMediaDevices::videoInputs().contains(camera_->cameraDevice())) {
            fail(qtTrId("call.camera_disconnected"));
        }
    });
}

CameraCapture::~CameraCapture()
{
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
                fail(qtTrId("call.binguschat_may_not_use"));
            }
        });
        return;
    case Qt::PermissionStatus::Denied:
        fail(qtTrId("call.binguschat_may_not_use"));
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
        fail(qtTrId("call.no_camera_found"));
        return;
    }

    camera_ = new QCamera { device, this };
    camera_->setCameraFormat(pick_format(device));

    connect(camera_, &QCamera::errorOccurred, this, [this](QCamera::Error error, const QString& message) {
        if (error != QCamera::NoError) {
            qWarning("The camera failed: %s", qUtf8Printable(message));
            fail(qtTrId("call.camera_failed"));
        }
    });

    session().setCamera(camera_);
    begin();
    set_sending(true);
    camera_->start();
}

void CameraCapture::stop()
{
    wanted_ = false;
    session().setCamera(nullptr);

    // Later, since this may run in one of its own signals.
    if (camera_ != nullptr) {
        camera_->stop();
        camera_->disconnect(this);
        camera_->deleteLater();
        camera_ = nullptr;
    }

    end();
}

void CameraCapture::fail(const QString& message)
{
    if (!wanted_) {
        return;
    }

    stop();
    emit failed(message);
}

} // namespace binguschat::ui
