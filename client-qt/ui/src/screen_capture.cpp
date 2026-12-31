// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "screen_capture.hpp"

#include <QGuiApplication>
#include <QScreen>
#include <QScreenCapture>
#include <QWindowCapture>

namespace binguschat::ui {

ScreenCapture::ScreenCapture(std::shared_ptr<core::VideoInput> input, QObject* parent)
    : VideoCapture { std::move(input), parent }
{
    connect(this, &VideoCapture::frame_changed, this, [this] { started_ = true; });
}

ScreenCapture::~ScreenCapture()
{
    stop();
}

bool ScreenCapture::system_picker()
{
    return QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
}

void ScreenCapture::start(const Source& source)
{
    bool live = live_;

    stop();
    wanted_ = true;
    source_ = source;

    // Before the first frame, an error is mostly the user closing the system's picker.
    auto failed = [this](const QString& message) {
        fail(started_ ? qtTrId("screen.screen_sharing_stopped").arg(message) : QString { });
    };

    // A window that closed, or the system's own control to stop sharing, ends the capture.
    auto activity = [this](bool active) {
        if (!active) {
            fail({ });
        }
    };

    if (const auto* window = std::get_if<QCapturableWindow>(&source)) {
        window_ = new QWindowCapture { this };
        window_->setWindow(*window);

        connect(window_, &QWindowCapture::errorOccurred, this, [failed](QWindowCapture::Error, const QString& message) { failed(message); });
        connect(window_, &QWindowCapture::activeChanged, this, activity);

        session().setWindowCapture(window_);
    } else {
        screen_ = new QScreenCapture { this };

        if (const auto* screen = std::get_if<QPointer<QScreen>>(&source); screen != nullptr && *screen != nullptr) {
            screen_->setScreen(*screen);
        } else if (!system_picker()) {
            screen_->setScreen(QGuiApplication::primaryScreen());
        }

        connect(screen_, &QScreenCapture::errorOccurred, this, [failed](QScreenCapture::Error, const QString& message) { failed(message); });
        connect(screen_, &QScreenCapture::activeChanged, this, activity);

        session().setScreenCapture(screen_);
    }

    begin();
    set_live(live);

    if (window_ != nullptr) {
        window_->start();
    } else {
        screen_->start();
    }
}

void ScreenCapture::stop()
{
    wanted_ = false;
    started_ = false;
    live_ = false;
    session().setScreenCapture(nullptr);
    session().setWindowCapture(nullptr);

    // Later, since this may run in one of their own signals.
    auto discard = [this](auto& capture) {
        if (capture != nullptr) {
            capture->stop();
            capture->disconnect(this);
            capture->deleteLater();
            capture = nullptr;
        }
    };

    discard(screen_);
    discard(window_);

    end();
}

void ScreenCapture::set_live(bool live)
{
    live_ = live;
    set_sending(live && wanted_);
}

bool ScreenCapture::active() const noexcept
{
    return wanted_;
}

void ScreenCapture::fail(const QString& message)
{
    if (!wanted_) {
        return;
    }

    stop();
    emit failed(message);
}

} // namespace binguschat::ui
