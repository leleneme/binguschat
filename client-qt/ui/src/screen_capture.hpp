// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "video_capture.hpp"

#include <QCapturableWindow>
#include <QPointer>

#include <variant>

class QScreen;
class QScreenCapture;
class QWindowCapture;

namespace binguschat::ui {

// A screen or window the user shares. It shows in the preview as soon as it starts, and goes to the
// call only while live.
class ScreenCapture : public VideoCapture {
    Q_OBJECT

public:
    // The system's picker, where there is one (the portal on Wayland), or a screen or window.
    using Source = std::variant<std::monostate, QPointer<QScreen>, QCapturableWindow>;

    explicit ScreenCapture(std::shared_ptr<core::VideoInput> input, QObject* parent = nullptr);
    ~ScreenCapture() override;

    ScreenCapture(const ScreenCapture&) = delete;
    ScreenCapture& operator=(const ScreenCapture&) = delete;
    ScreenCapture(ScreenCapture&&) = delete;
    ScreenCapture& operator=(ScreenCapture&&) = delete;

    // Whether the system picks what is shared, so the app has no screens or windows to offer.
    [[nodiscard]] static bool system_picker();

    // Replaces what is captured. Without a system picker, an empty source is the primary screen.
    // Sending goes on across a restart, so another source takes the live one's place.
    void start(const Source& source);
    void stop();
    void set_live(bool live);

    // What was last started.
    [[nodiscard]] const Source& source() const noexcept { return source_; }

    [[nodiscard]] bool active() const noexcept;

private:
    void fail(const QString& message);

    QPointer<QScreenCapture> screen_;
    QPointer<QWindowCapture> window_;
    Source source_;
    bool wanted_ = false;
    bool live_ = false;
    bool started_ = false;
};

} // namespace binguschat::ui
