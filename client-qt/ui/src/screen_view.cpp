// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "screen_view.hpp"

#include "bridge.hpp"
#include "quick.hpp"
#include "video_feeds.hpp"
#include "video_item.hpp"
#include "voice_store.hpp"

#include <QHash>
#include <QQmlError>
#include <QScreen>
#include <QTimer>
#include <QWidget>

#include <utility>

namespace binguschat::ui {

namespace {

    constexpr QSize WINDOW_SIZE { 480, 270 };
    constexpr int WINDOW_MARGIN = 24;

    QHash<QString, QPointer<ScreenWindow>> windows;

    // Above the numbers ChannelTabs gives its views, which count up from 1.
    quint64 last_view = quint64 { 1 } << 63U;

} // namespace

ScreenWatch::ScreenWatch(VoiceStore& voice, const QString& member_id, QObject* parent)
    : QObject { parent }
    , voice_ { &voice }
    , member_id_ { member_id }
{
    connect(&voice, &VoiceStore::screen_sound_changed, this, [this](const QString& id) {
        if (id == member_id_) {
            emit sound_changed();
        }
    });
}

double ScreenWatch::volume() const
{
    return voice_ != nullptr ? voice_->screen_sound(member_id_).volume : 1;
}

bool ScreenWatch::sound_muted() const
{
    return voice_ != nullptr && voice_->screen_sound(member_id_).muted;
}

void ScreenWatch::set_full_screen(bool full_screen)
{
    if (full_screen != full_screen_) {
        full_screen_ = full_screen;
        emit full_screen_changed();
    }
}

void ScreenWatch::attach_video(VideoItem* item)
{
    video_ = item;
    emit video_attached();
}

void ScreenWatch::toggle_sound()
{
    if (voice_ == nullptr) {
        return;
    }

    VoiceStore::ScreenSound sound = voice_->screen_sound(member_id_);
    sound.muted = !sound.muted;

    // Unmuting at no volume would still be silent.
    if (!sound.muted && sound.volume < 0.005F) {
        sound.volume = 1;
    }

    voice_->set_screen_sound(member_id_, sound);
}

void ScreenWatch::set_volume(double volume)
{
    if (voice_ != nullptr) {
        voice_->set_screen_sound(member_id_, { static_cast<float>(volume), false });
    }
}

void ScreenWatch::toggle_full_screen()
{
    emit full_screen_requested(!full_screen_);
}

void ScreenWatch::leave_full_screen()
{
    if (full_screen_) {
        emit full_screen_requested(false);
    }
}

void ScreenWindow::show_screen(Bridge& bridge, VoiceStore& voice, const QString& member_id, const QString& title, bool full_screen, QWidget* near)
{
    ScreenWindow* window = windows.value(member_id);
    QScreen* screen = near->screen();

    if (window == nullptr) {
        window = new ScreenWindow { bridge, voice, member_id, full_screen };
        window->setTitle(title);
        window->setScreen(screen);
        windows.insert(member_id, window);

        // It goes with the window it was opened from.
        QObject::connect(near->window(), &QObject::destroyed, window, [window] { window->close(); });

        if (full_screen) {
            window->setGeometry(screen->geometry());
        } else {
            QRect room = screen->availableGeometry();
            window->resize(WINDOW_SIZE);
            window->setPosition(room.right() - WINDOW_SIZE.width() - WINDOW_MARGIN, room.bottom() - WINDOW_SIZE.height() - WINDOW_MARGIN);
        }
    }

    if (full_screen) {
        window->showFullScreen();
    } else if (!window->isVisible()) {
        window->show();
    }

    window->raise();
    window->requestActivate();
}

void ScreenWindow::raise_screen(const QString& member_id)
{
    if (ScreenWindow* window = windows.value(member_id)) {
        if (window->windowState() == Qt::WindowMinimized) {
            window->showNormal();
        }

        window->raise();
        window->requestActivate();
    }
}

ScreenWindow::ScreenWindow(Bridge& bridge, VoiceStore& voice, const QString& member_id, bool full_screen)
    : QQuickView { &quick_engine(), nullptr }
    , bridge_ { bridge }
    , voice_ { &voice }
    , feeds_ { &voice.feeds() }
    , member_id_ { member_id }
    , view_ { ++last_view }
    , opened_full_screen_ { full_screen }
    , watch_ { new ScreenWatch { voice, member_id, this } }
{
    setFlags(Qt::Window | Qt::WindowStaysOnTopHint);
    setColor(Qt::black);
    setResizeMode(QQuickView::SizeRootObjectToView);
    setMinimumSize(WINDOW_SIZE / 2);

    setInitialProperties({ { QStringLiteral("watch"), QVariant::fromValue(watch_) } });
    loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("ScreenWindow"));

    for (const QQmlError& error : errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    connect(watch_, &ScreenWatch::video_attached, this, &ScreenWindow::show_frame);

    connect(watch_, &ScreenWatch::full_screen_requested, this, [this](bool full) {
        if (full) {
            showFullScreen();
        } else {
            showNormal();
        }
    });

    // However full screen was left: with the button, Esc, or the window manager.
    connect(this, &QWindow::windowStateChanged, this, [this](Qt::WindowState state) {
        bool was_full_screen = watch_->full_screen();
        watch_->set_full_screen(state == Qt::WindowFullScreen);

        if (was_full_screen && state != Qt::WindowFullScreen && opened_full_screen_) {
            QTimer::singleShot(0, this, &QWindow::close);
        }
    });

    connect(this, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible && !std::exchange(closing_, true)) {
            deleteLater();
        }
    });

    connect(feeds_, &VideoFeeds::frame_arrived, this, [this](const QString& id, core::VideoSource source) {
        if (id == member_id_ && source == core::VideoSource::SCREEN) {
            show_frame();
        }
    });

    connect(voice_, &VoiceStore::watched_screens_changed, this, [this] {
        if (!voice_->watching_screen(member_id_)) {
            close();
        }
    });

    feeds_->hold(member_id_, core::VideoSource::SCREEN);
    bridge_.watch_video(view_, member_id_, core::VideoSource::SCREEN, core::VideoQuality::HIGH);
    voice_->set_screen_in_window(member_id_, true);
}

ScreenWindow::~ScreenWindow()
{
    windows.remove(member_id_);

    // The view's items let go of the watch before it goes.
    setSource({ });

    // The call view watches the screen again before this window lets go, so the subscription and its
    // sound go on. The voice store may be gone already when the app quits.
    if (voice_ != nullptr) {
        voice_->set_screen_in_window(member_id_, false);
    }

    bridge_.unwatch_video(view_, member_id_, core::VideoSource::SCREEN);

    if (feeds_ != nullptr) {
        feeds_->release(member_id_, core::VideoSource::SCREEN);
    }
}

void ScreenWindow::show_frame()
{
    if (feeds_ == nullptr || watch_->video() == nullptr) {
        return;
    }

    if (auto frame = feeds_->frame(member_id_, core::VideoSource::SCREEN)) {
        watch_->video()->show_frame(std::move(frame));
    }
}

} // namespace binguschat::ui
