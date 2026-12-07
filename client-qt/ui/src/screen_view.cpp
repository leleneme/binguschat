// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "screen_view.hpp"

#include "bridge.hpp"
#include "icons.hpp"
#include "video_feeds.hpp"
#include "video_tile.hpp"
#include "voice_store.hpp"

#include <QHBoxLayout>
#include <QHash>
#include <QKeyEvent>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QWindowStateChangeEvent>

#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int CONTROL_ICON_SIDE = 18;
    constexpr int CONTROLS_MARGIN = 12;
    constexpr int HIDE_CONTROLS_MS = 2500;
    constexpr QSize WINDOW_SIZE { 480, 270 };
    constexpr int WINDOW_MARGIN = 24;

    QHash<QString, QPointer<ScreenWindow>> windows;

    // Above the numbers ChannelTabs gives its views, which count up from 1.
    quint64 last_view = quint64 { 1 } << 63U;

    QString sound_icon(const VoiceStore::ScreenSound& sound)
    {
        if (sound.muted || sound.volume < 0.005F) {
            return QStringLiteral("volume-x");
        }

        if (sound.volume < 0.34F) {
            return QStringLiteral("volume");
        }

        return sound.volume < 0.84F ? QStringLiteral("volume-1") : QStringLiteral("volume-2");
    }

} // namespace

ScreenControls::ScreenControls(VoiceStore& voice, const QString& member_id, QWidget* parent)
    : QWidget { parent }
    , voice_ { voice }
    , member_id_ { member_id }
    , sound_ { new IconButton { QStringLiteral("volume-2"), this } }
    , volume_ { new QSlider { Qt::Horizontal, this } }
    , pop_out_ { new IconButton { QStringLiteral("external-link"), this } }
    , full_screen_ { new IconButton { QStringLiteral("maximize"), this } }
    , stop_ { new IconButton { QStringLiteral("eye-off"), this } }
{
    setObjectName("screen_controls");
    setAttribute(Qt::WA_StyledBackground);

    // White on the dark bar, in either theme.
    QPalette colors = palette();
    colors.setColor(QPalette::ButtonText, Qt::white);
    colors.setColor(QPalette::PlaceholderText, QColor { 255, 255, 255, 200 });
    setPalette(colors);

    for (IconButton* button : { sound_, pop_out_, full_screen_, stop_ }) {
        button->set_icon_side(CONTROL_ICON_SIDE);
    }

    volume_->setRange(0, static_cast<int>(core::MAX_SCREEN_VOLUME * 100));
    volume_->setFixedWidth(96);

    pop_out_->setToolTip(tr("Pop Out"));
    stop_->setToolTip(tr("Stop Watching"));

    auto* layout = new QHBoxLayout { this };
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(2);
    layout->addWidget(sound_);
    layout->addWidget(volume_);
    layout->addSpacing(8);
    layout->addWidget(pop_out_);
    layout->addWidget(full_screen_);
    layout->addWidget(stop_);

    connect(sound_, &QToolButton::clicked, this, [this] {
        VoiceStore::ScreenSound sound = voice_.screen_sound(member_id_);
        sound.muted = !sound.muted;

        // Unmuting at no volume would still be silent.
        if (!sound.muted && sound.volume < 0.005F) {
            sound.volume = 1;
        }

        voice_.set_screen_sound(member_id_, sound);
    });

    connect(volume_, &QSlider::valueChanged, this, [this](int value) { voice_.set_screen_sound(member_id_, { static_cast<float>(value) / 100, false }); });

    connect(&voice_, &VoiceStore::screen_sound_changed, this, [this](const QString& id) {
        if (id == member_id_) {
            update_sound();
        }
    });

    connect(pop_out_, &QToolButton::clicked, this, &ScreenControls::pop_out_clicked);
    connect(full_screen_, &QToolButton::clicked, this, &ScreenControls::full_screen_clicked);
    connect(stop_, &QToolButton::clicked, this, &ScreenControls::stop_clicked);

    set_full_screen(false);
    update_sound();
}

void ScreenControls::show_buttons(bool pop_out, bool stop)
{
    pop_out_->setVisible(pop_out);
    stop_->setVisible(stop);
    adjustSize();
}

void ScreenControls::set_full_screen(bool full_screen)
{
    full_screen_->set_icon(full_screen ? QStringLiteral("minimize") : QStringLiteral("maximize"));
    full_screen_->setToolTip(full_screen ? tr("Exit Full Screen") : tr("Full Screen"));
}

void ScreenControls::update_sound()
{
    VoiceStore::ScreenSound sound = voice_.screen_sound(member_id_);
    auto percent = static_cast<int>(std::lround(sound.volume * 100));

    QSignalBlocker blocker { volume_ };
    volume_->setValue(percent);
    volume_->setToolTip(tr("Volume: %1%").arg(percent));

    sound_->set_icon(sound_icon(sound));
    sound_->setToolTip(sound.muted ? tr("Unmute") : tr("Mute"));
}

void ScreenWindow::show_screen(Bridge& bridge, VoiceStore& voice, const QString& member_id, const QString& title, bool full_screen, QWidget* near)
{
    ScreenWindow* window = windows.value(member_id);
    QScreen* screen = near->screen();

    if (window == nullptr) {
        window = new ScreenWindow { bridge, voice, member_id, full_screen, near->window() };
        window->setWindowTitle(title);
        windows.insert(member_id, window);

        if (full_screen) {
            window->setGeometry(screen->geometry());
        } else {
            QRect room = screen->availableGeometry();
            window->resize(WINDOW_SIZE);
            window->move(room.right() - WINDOW_SIZE.width() - WINDOW_MARGIN, room.bottom() - WINDOW_SIZE.height() - WINDOW_MARGIN);
        }
    }

    if (full_screen) {
        window->showFullScreen();
    } else if (!window->isVisible()) {
        window->show();
    }

    window->raise();
    window->activateWindow();
}

void ScreenWindow::raise_screen(const QString& member_id)
{
    if (ScreenWindow* window = windows.value(member_id)) {
        if (window->isMinimized()) {
            window->showNormal();
        }

        window->raise();
        window->activateWindow();
    }
}

ScreenWindow::ScreenWindow(Bridge& bridge, VoiceStore& voice, const QString& member_id, bool full_screen, QWidget* parent)
    : QWidget { parent, Qt::Window | Qt::WindowStaysOnTopHint }
    , bridge_ { bridge }
    , voice_ { &voice }
    , feeds_ { &voice.feeds() }
    , member_id_ { member_id }
    , view_ { ++last_view }
    , opened_full_screen_ { full_screen }
    , video_ { new VideoTile { this } }
    , controls_ { new ScreenControls { voice, member_id, this } }
    , hide_timer_ { new QTimer { this } }
{
    setAttribute(Qt::WA_DeleteOnClose);
    setMinimumSize(WINDOW_SIZE / 2);

    video_->set_background(Qt::black);
    video_->setMouseTracking(true);
    video_->installEventFilter(this);

    controls_->show_buttons(false, false);
    controls_->hide();

    hide_timer_->setSingleShot(true);
    hide_timer_->setInterval(HIDE_CONTROLS_MS);

    connect(hide_timer_, &QTimer::timeout, this, [this] {
        if (controls_->underMouse()) {
            hide_timer_->start();
            return;
        }

        controls_->hide();

        if (isFullScreen()) {
            setCursor(Qt::BlankCursor);
        }
    });

    connect(controls_, &ScreenControls::full_screen_clicked, this, &ScreenWindow::toggle_full_screen);

    connect(feeds_, &VideoFeeds::frame_arrived, this, [this](const QString& id, core::VideoSource source) {
        if (id == member_id_ && source == core::VideoSource::SCREEN) {
            video_->show_frame(feeds_->frame(id, source));
        }
    });

    connect(voice_, &VoiceStore::watched_screens_changed, this, [this] {
        if (!voice_->watching_screen(member_id_)) {
            close();
        }
    });

    feeds_->hold(member_id_, core::VideoSource::SCREEN);
    bridge_.watch_video(view_, member_id_, core::VideoSource::SCREEN, core::VideoQuality::HIGH);

    if (auto frame = feeds_->frame(member_id_, core::VideoSource::SCREEN)) {
        video_->show_frame(std::move(frame));
    }

    voice_->set_screen_in_window(member_id_, true);
}

ScreenWindow::~ScreenWindow()
{
    windows.remove(member_id_);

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

bool ScreenWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == video_) {
        if (event->type() == QEvent::MouseMove) {
            show_controls();
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            toggle_full_screen();
        }
    }

    return QWidget::eventFilter(watched, event);
}

void ScreenWindow::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);

    if (event->type() != QEvent::WindowStateChange) {
        return;
    }

    controls_->set_full_screen(isFullScreen());
    place_controls();

    if (!isFullScreen()) {
        unsetCursor();
    }

    // However full screen was left: with the button, Esc, or the window manager.
    bool was_full_screen = (static_cast<QWindowStateChangeEvent*>(event)->oldState() & Qt::WindowFullScreen) != 0;

    if (was_full_screen && !isFullScreen() && opened_full_screen_) {
        QTimer::singleShot(0, this, &QWidget::close);
    }
}

void ScreenWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && isFullScreen()) {
        showNormal();
        return;
    }

    QWidget::keyPressEvent(event);
}

void ScreenWindow::resizeEvent(QResizeEvent*)
{
    video_->setGeometry(rect());
    place_controls();
}

void ScreenWindow::toggle_full_screen()
{
    if (isFullScreen()) {
        showNormal();
    } else {
        showFullScreen();
    }
}

void ScreenWindow::show_controls()
{
    unsetCursor();
    controls_->show();
    controls_->raise();
    hide_timer_->start();
}

void ScreenWindow::place_controls()
{
    controls_->adjustSize();
    controls_->move((width() - controls_->width()) / 2, height() - controls_->height() - CONTROLS_MARGIN);
}

} // namespace binguschat::ui
