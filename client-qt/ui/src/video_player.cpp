// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_player.hpp"

#include "attachment_previews.hpp"
#include "quick.hpp"

#include <QQmlError>
#include <QScreen>
#include <QTime>
#include <QUrl>
#include <QtAudio>

#include <algorithm>
#include <chrono>
#include <utility>

namespace binguschat::ui {

namespace {

    // Dragging the time slider asks for many places in a row; the media goes to the newest this often.
    constexpr std::chrono::milliseconds SEEK_INTERVAL { 80 };

    struct Sound {
        double volume = 1;
        bool muted = false;
    };

    // Every video plays as loud as the last one was set to, until the app quits.
    Sound sound;

    QString clock_text(qint64 milliseconds)
    {
        QTime time = QTime::fromMSecsSinceStartOfDay(static_cast<int>(milliseconds));
        return time.toString(time.hour() > 0 ? QStringLiteral("h:mm:ss") : QStringLiteral("m:ss"));
    }

} // namespace

VideoPlayer::VideoPlayer(AttachmentPreviews& previews, const QString& origin, const QString& attachment_id, const QString& filename, QObject* parent)
    : QObject { parent }
    , previews_ { previews }
    , origin_ { origin }
    , attachment_id_ { attachment_id }
    , filename_ { filename }
{
    seek_timer_.setSingleShot(true);
    seek_timer_.setInterval(SEEK_INTERVAL);

    connect(&seek_timer_, &QTimer::timeout, this, [this] { media_.setPosition(position_); });

    media_.setVideoSink(&sink_);
    media_.setAudioOutput(&audio_);

    // Frames come from the media's own thread.
    connect(&sink_, &QVideoSink::videoFrameChanged, this, &VideoPlayer::show_frame);

    connect(&media_, &QMediaPlayer::playbackStateChanged, this, &VideoPlayer::playing_changed);
    connect(&media_, &QMediaPlayer::durationChanged, this, &VideoPlayer::position_changed);

    connect(&media_, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
        if (!seek_timer_.isActive()) {
            position_ = position;
            emit position_changed();
        }
    });

    connect(&media_, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (loading_ && (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia)) {
            loading_ = false;
            emit changed();
        }
    });

    connect(&media_, &QMediaPlayer::errorOccurred, this, [this] { fail(tr("The video could not be played.")); });

    connect(&previews_, &AttachmentPreviews::changed, this, [this] {
        if (file_.isEmpty() && error_.isEmpty()) {
            if (QString ready = previews_.file(origin_, attachment_id_); !ready.isEmpty()) {
                load(ready);
            }
        }
    });

    connect(&previews_, &AttachmentPreviews::failed, this, [this](const QString& failed_origin, const QString& id, const QString& message) {
        if (file_.isEmpty() && failed_origin == origin_ && id == attachment_id_) {
            fail(tr("Could not load the video: %1").arg(message));
        }
    });

    start();
}

void VideoPlayer::start()
{
    wanted_ = true;
    loading_ = true;
    error_.clear();
    file_.clear();
    emit changed();

    if (QString file = previews_.fetch(origin_, attachment_id_); !file.isEmpty()) {
        load(file);
    }
}

void VideoPlayer::load(const QString& file)
{
    file_ = file;
    emit changed();

    // Again after a failure, the same file would be no new source.
    media_.setSource({ });
    media_.setSource(QUrl::fromLocalFile(file));

    if (wanted_) {
        play();
    } else {
        pause();
    }
}

void VideoPlayer::fail(const QString& message)
{
    loading_ = false;
    error_ = message;
    emit changed();
}

bool VideoPlayer::playing() const
{
    return media_.playbackState() == QMediaPlayer::PlayingState;
}

qint64 VideoPlayer::duration() const
{
    return media_.duration();
}

QString VideoPlayer::time() const
{
    return QStringLiteral("%1 / %2").arg(clock_text(position_), clock_text(duration()));
}

double VideoPlayer::volume() const
{
    return sound.volume;
}

bool VideoPlayer::sound_muted() const
{
    return sound.muted;
}

void VideoPlayer::set_full_screen(bool full_screen)
{
    if (full_screen != full_screen_) {
        full_screen_ = full_screen;
        emit full_screen_changed();
    }
}

void VideoPlayer::attach_video(VideoItem* item)
{
    views_.removeIf([](const QPointer<VideoItem>& view) { return view.isNull(); });
    views_.push_back(item);
    item->set_from_file(true);

    connect(item, &QObject::destroyed, this, &VideoPlayer::views_changed);
    connect(item, &QQuickItem::visibleChanged, this, &VideoPlayer::views_changed);

    show_frame();
}

void VideoPlayer::toggle()
{
    if (file_.isEmpty() || !error_.isEmpty()) {
        start();
    } else if (playing()) {
        pause();
    } else {
        play();
    }
}

void VideoPlayer::play()
{
    wanted_ = true;

    // Another video may have changed it since.
    apply_sound();
    media_.play();
}

void VideoPlayer::pause()
{
    wanted_ = false;

    if (!file_.isEmpty()) {
        media_.pause();
    }
}

void VideoPlayer::seek(qint64 position)
{
    position_ = std::clamp<qint64>(position, 0, std::max<qint64>(0, duration()));
    emit position_changed();

    if (!seek_timer_.isActive()) {
        seek_timer_.start();
    }
}

void VideoPlayer::toggle_sound()
{
    sound.muted = !sound.muted;

    // Unmuting at no volume would still be silent.
    if (!sound.muted && sound.volume < 0.005) {
        sound.volume = 1;
    }

    apply_sound();
}

void VideoPlayer::set_volume(double volume)
{
    sound = { std::clamp(volume, 0.0, 1.0), false };
    apply_sound();
}

void VideoPlayer::apply_sound()
{
    // The slider follows how loud it is heard, which is not how strong the signal is.
    audio_.setVolume(QtAudio::convertVolume(static_cast<float>(sound.volume), QtAudio::LogarithmicVolumeScale, QtAudio::LinearVolumeScale));
    audio_.setMuted(sound.muted);
    emit sound_changed();
}

void VideoPlayer::toggle_full_screen()
{
    emit full_screen_requested(!full_screen_);
}

void VideoPlayer::leave_full_screen()
{
    if (full_screen_) {
        emit full_screen_requested(false);
    }
}

void VideoPlayer::save()
{
    // The dialog belongs to the main window, which full screen covers.
    leave_full_screen();
    emit save_requested();
}

void VideoPlayer::show_frame()
{
    // The media clears its picture when it stops; the last one stays shown.
    if (QVideoFrame frame = sink_.videoFrame(); frame.isValid()) {
        frame_ = frame;
    }

    for (const QPointer<VideoItem>& view : std::as_const(views_)) {
        if (view != nullptr && view->isVisible()) {
            view->show_frame(frame_);
        }
    }
}

void VideoPlayer::views_changed()
{
    show_frame();

    // Later, since a message's parts are made again when it changes: only a video that stays out of
    // sight is paused.
    QTimer::singleShot(0, this, [this] {
        if (std::ranges::none_of(views_, [](const QPointer<VideoItem>& view) { return view != nullptr && view->isVisible(); })) {
            pause();
        }
    });
}

void VideoWindow::show_video(VideoPlayer& player, QWindow& near)
{
    auto* window = new VideoWindow { player, near };
    window->showFullScreen();
    window->requestActivate();
}

VideoWindow::VideoWindow(VideoPlayer& player, QWindow& near)
    : QQuickView { &quick_engine(), nullptr }
    , player_ { &player }
{
    setTitle(player.filename());
    setColor(Qt::black);
    setResizeMode(QQuickView::SizeRootObjectToView);
    setScreen(near.screen());
    setGeometry(near.screen()->geometry());

    setInitialProperties({ { QStringLiteral("player"), QVariant::fromValue(&player) } });
    loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("VideoWindow"));

    for (const QQmlError& error : errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    connect(&near, &QObject::destroyed, this, [this] { close(); });
    connect(&player, &QObject::destroyed, this, [this] { close(); });

    connect(&player, &VideoPlayer::full_screen_requested, this, [this](bool full_screen) {
        if (!full_screen) {
            close();
        }
    });

    // However full screen was left: with the button, Esc, or the window manager.
    connect(this, &QWindow::windowStateChanged, this, [this](Qt::WindowState state) {
        if (state == Qt::WindowFullScreen) {
            player_->set_full_screen(true);
        } else if (player_ != nullptr && player_->full_screen()) {
            QTimer::singleShot(0, this, &QWindow::close);
        }
    });

    connect(this, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible && !std::exchange(closing_, true)) {
            if (player_ != nullptr) {
                player_->set_full_screen(false);
            }

            deleteLater();
        }
    });
}

VideoWindow::~VideoWindow()
{
    // The view's items bind to the player.
    setSource({ });
}

} // namespace binguschat::ui
