// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/video.hpp>

#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QObject>
#include <QPointer>
#include <QVideoFrame>
#include <QVideoSink>

#include <atomic>
#include <memory>
#include <mutex>

class QCamera;

namespace binguschat::ui {

// The default camera while the user shares it. Every frame goes to the call; the newest is kept for
// the user's own tile.
class CameraCapture : public QObject {
    Q_OBJECT

public:
    explicit CameraCapture(std::shared_ptr<core::VideoInput> input, QObject* parent = nullptr);
    ~CameraCapture() override;

    CameraCapture(const CameraCapture&) = delete;
    CameraCapture& operator=(const CameraCapture&) = delete;
    CameraCapture(CameraCapture&&) = delete;
    CameraCapture& operator=(CameraCapture&&) = delete;

    void start();
    void stop();

    // The newest frame; invalid while stopped.
    [[nodiscard]] QVideoFrame frame();

signals:
    // A new frame, at most once per frame().
    void frame_changed();

    // The camera could not start, failed or was unplugged, and capture stopped. Ready to show.
    void failed(const QString& message);

private:
    void open();
    void fail(const QString& message);
    void capture(const QVideoFrame& frame);

    std::shared_ptr<core::VideoInput> input_;
    QMediaDevices devices_;
    QMediaCaptureSession session_;
    QVideoSink sink_;
    QPointer<QCamera> camera_;
    bool wanted_ = false;
    std::atomic<bool> capturing_ = false;

    // Held while a frame is handled, so stopping can wait for the one in flight.
    std::mutex delivering_;

    std::mutex mutex_;
    QVideoFrame frame_;
    bool pending_ = false;
};

} // namespace binguschat::ui
