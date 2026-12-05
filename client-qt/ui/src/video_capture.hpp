// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/video.hpp>

#include <QMediaCaptureSession>
#include <QObject>
#include <QVideoFrame>
#include <QVideoSink>

#include <atomic>
#include <memory>
#include <mutex>

namespace binguschat::ui {

// Frames from a capture session: each is sent to the call while sending, and the newest is kept for
// the user's own tile.
class VideoCapture : public QObject {
    Q_OBJECT

public:
    explicit VideoCapture(std::shared_ptr<core::VideoInput> input, QObject* parent = nullptr);
    ~VideoCapture() override;

    VideoCapture(const VideoCapture&) = delete;
    VideoCapture& operator=(const VideoCapture&) = delete;
    VideoCapture(VideoCapture&&) = delete;
    VideoCapture& operator=(VideoCapture&&) = delete;

    // The newest frame; invalid while stopped.
    [[nodiscard]] QVideoFrame frame();

    // Whether the call takes frames in `format` without converting them first.
    [[nodiscard]] static bool sendable(QVideoFrameFormat::PixelFormat format);

signals:
    // A new frame, at most once per frame().
    void frame_changed();

    // Capture could not start, failed or ended, and stopped. Empty when there is nothing to tell the
    // user, such as a picker they closed. Ready to show.
    void failed(const QString& message);

protected:
    [[nodiscard]] QMediaCaptureSession& session() noexcept;

    // Frames are handled from now on.
    void begin();

    // No frame is handled once this returns, and the newest is forgotten.
    void end();

    void set_sending(bool sending);

private:
    void capture(const QVideoFrame& frame);

    std::shared_ptr<core::VideoInput> input_;
    QMediaCaptureSession session_;
    QVideoSink sink_;
    std::atomic<bool> capturing_ = false;
    std::atomic<bool> sending_ = false;

    // Held while a frame is handled, so ending can wait for the one in flight.
    std::mutex delivering_;

    std::mutex mutex_;
    QVideoFrame frame_;
    bool pending_ = false;
};

} // namespace binguschat::ui
