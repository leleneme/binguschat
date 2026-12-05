// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "video_capture.hpp"

#include <QMediaDevices>
#include <QPointer>

class QCamera;

namespace binguschat::ui {

// The default camera while the user shares it. Every frame goes to the call; the newest is kept for
// the user's own tile.
class CameraCapture : public VideoCapture {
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

private:
    void open();
    void fail(const QString& message);

    QMediaDevices devices_;
    QPointer<QCamera> camera_;
    bool wanted_ = false;
};

} // namespace binguschat::ui
