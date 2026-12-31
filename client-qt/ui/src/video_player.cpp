// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_player.hpp"

#include "bridge.hpp"
#include "video_file.hpp"

#include <binguschat/core/media_stream.hpp>

#include <QAudio>
#include <QAudioOutput>
#include <QIODevice>
#include <QWindow>

#include <algorithm>
#include <array>
#include <chrono>
#include <span>
#include <utility>

namespace binguschat::ui {

using namespace std::chrono_literals;

namespace {

    constexpr auto STALL_TIME = 500ms;

    // Rows are made again when their message changes; the video goes on through that.
    constexpr auto UNSEEN_TIME = 250ms;
    constexpr auto FORGET_TIME = 60s;

} // namespace

// Read by the player's own threads.
class StreamDevice : public QIODevice {
public:
    explicit StreamDevice(std::shared_ptr<core::MediaStream> stream)
        : stream_ { std::move(stream) }
    {
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    [[nodiscard]] bool isSequential() const override { return false; }
    [[nodiscard]] qint64 size() const override { return stream_->size().value_or(0); }

protected:
    qint64 readData(char* data, qint64 max) override
    {
        if (!checked_) {
            std::array<char, VIDEO_START_BYTES> start { };
            video_ = read_at(0, start) == VIDEO_START_BYTES && starts_like_video(start);
            checked_ = true;
        }

        return video_ ? read_at(pos(), std::span { data, static_cast<std::size_t>(max) }) : -1;
    }

    qint64 writeData(const char*, qint64) override { return -1; }

private:
    qint64 read_at(qint64 offset, std::span<char> into)
    {
        qint64 max = std::ssize(into);
        qint64 total = 0;

        while (total < max) {
            auto count = stream_->read(offset + total, into.subspan(static_cast<std::size_t>(total)));

            if (!count) {
                return total > 0 ? total : -1;
            }

            if (*count == 0) {
                break;
            }

            total += static_cast<qint64>(*count);
        }

        return total;
    }

    std::shared_ptr<core::MediaStream> stream_;
    bool checked_ = false;
    bool video_ = false;
};

VideoPlayer::VideoPlayer(Bridge& bridge, QWindow& host, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , host_ { host }
{
    stall_.setInterval(STALL_TIME);
    stall_.setSingleShot(true);
    unseen_.setInterval(UNSEEN_TIME);
    unseen_.setSingleShot(true);
    forgotten_.setInterval(FORGET_TIME);
    forgotten_.setSingleShot(true);

    connect(&stall_, &QTimer::timeout, this, [this] { set_state(playing_, playing_); });
    connect(&forgotten_, &QTimer::timeout, this, &VideoPlayer::stop);

    connect(&unseen_, &QTimer::timeout, this, [this] {
        if (player_) {
            player_->pause();
        }

        forgotten_.start();
    });

    // Frames arrive from the player's thread.
    connect(
        &sink_, &QVideoSink::videoFrameChanged, this,
        [this](const QVideoFrame& frame) {
            if (!player_ || !frame.isValid()) {
                return;
            }

            frame_ = frame;

            for (const auto& output : std::as_const(outputs_)) {
                if (output) {
                    output->setVideoFrame(frame);
                }
            }
        },
        Qt::QueuedConnection);

    connect(&host_, &QWindow::windowStateChanged, this, [this](Qt::WindowState state) {
        if (full_screen_ && state != Qt::WindowFullScreen) {
            full_screen_ = false;
            emit full_screen_changed();
        }
    });
}

VideoPlayer::~VideoPlayer()
{
    close();
}

void VideoPlayer::activate(const VideoSource& source)
{
    if (source.item == source_.item) {
        toggle();
        return;
    }

    stop();
    source_ = source;
    emit item_changed();
    open(0);
}

void VideoPlayer::toggle()
{
    if (source_.item.isEmpty()) {
        return;
    }

    if (!player_) {
        open(position_);
    } else if (playing_) {
        player_->pause();
    } else {
        player_->play();
    }
}

void VideoPlayer::stop()
{
    set_full_screen(false);
    close();

    source_ = { };
    error_.clear();
    position_ = 0;
    duration_ = 0;
    set_state(false, false);
    emit position_changed();
    emit item_changed();
}

void VideoPlayer::open(qint64 position)
{
    close();
    error_.clear();
    resume_at_ = position;

    stream_ = source_.attachment_id.isEmpty() ? bridge_.open_linked_video(source_.url)
                                               : bridge_.open_attachment(source_.origin, source_.attachment_id);
    device_ = std::make_unique<StreamDevice>(stream_);
    player_ = std::make_unique<QMediaPlayer>();
    audio_ = new QAudioOutput { player_.get() };
    apply_sound();

    player_->setAudioOutput(audio_);
    player_->setVideoSink(&sink_);

    connect(player_.get(), &QMediaPlayer::mediaStatusChanged, this, &VideoPlayer::status_changed);

    // The player must outlive its own signal.
    connect(
        player_.get(), &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& text) {
            qWarning("Cannot play the video: %s", qUtf8Printable(text));
            fail();
        },
        Qt::QueuedConnection);

    connect(player_.get(), &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
        bool playing = state == QMediaPlayer::PlayingState;
        set_state(playing, playing && waiting_);

        if (playing) {
            stall_.start();
        }
    });

    connect(player_.get(), &QMediaPlayer::positionChanged, this, [this](qint64 now) {
        if (resume_at_ > 0) {
            return;
        }

        position_ = now;
        emit position_changed();

        if (playing_) {
            set_state(true, false);
            stall_.start();
        }
    });

    connect(player_.get(), &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
        duration_ = std::max<qint64>(0, duration);
        emit position_changed();
    });

    set_state(true, true);
    player_->setSourceDevice(device_.get());
    player_->play();
}

// The stream first: the player waits for its threads, which may be waiting for data.
void VideoPlayer::close()
{
    if (stream_) {
        stream_->close();
    }

    if (player_) {
        player_->disconnect(this);
    }

    player_.reset();
    audio_ = nullptr;
    device_.reset();
    stream_.reset();
    frame_ = { };
    stall_.stop();
    unseen_.stop();
    forgotten_.stop();
}

void VideoPlayer::status_changed(QMediaPlayer::MediaStatus status)
{
    if (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia) {
        if (qint64 position = std::exchange(resume_at_, 0); position > 0) {
            player_->setPosition(position);
        }
    }

    // A download that fails partway looks like the end of the file.
    if (status == QMediaPlayer::EndOfMedia && !stream_->failure().empty()) {
        QMetaObject::invokeMethod(this, [this, stream = stream_] {
            if (stream == stream_) {
                fail();
            }
        }, Qt::QueuedConnection);
    }
}

void VideoPlayer::fail()
{
    if (!stream_) {
        return;
    }

    std::string network = stream_->failure();

    if (!network.empty()) {
        qWarning("Cannot download the video: %s", network.c_str());
    }

    close();
    error_ = network.empty() ? qtTrId("video.could_not_play_video") : qtTrId("video.could_not_download_video");
    set_state(false, false);
    emit state_changed();
}

void VideoPlayer::set_state(bool playing, bool waiting)
{
    if (playing != playing_ || waiting != waiting_) {
        playing_ = playing;
        waiting_ = waiting;
        emit state_changed();
    }
}

void VideoPlayer::seek(qint64 position)
{
    position_ = std::clamp<qint64>(position, 0, duration_);
    emit position_changed();

    if (player_) {
        player_->setPosition(position_);

        if (playing_) {
            stall_.start();
        }
    }
}

void VideoPlayer::set_volume(qreal volume)
{
    volume_ = std::clamp(volume, 0.0, 1.0);
    muted_ = false;
    apply_sound();
    emit sound_changed();
}

void VideoPlayer::set_muted(bool muted)
{
    muted_ = muted;
    apply_sound();
    emit sound_changed();
}

void VideoPlayer::apply_sound()
{
    if (audio_ != nullptr) {
        audio_->setVolume(QAudio::convertVolume(static_cast<float>(volume_), QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale));
        audio_->setMuted(muted_);
    }
}

void VideoPlayer::set_full_screen(bool full_screen)
{
    if (full_screen == full_screen_ || (full_screen && source_.item.isEmpty())) {
        return;
    }

    full_screen_ = full_screen;
    emit full_screen_changed();

    if (full_screen) {
        window_states_ = host_.windowStates();
        host_.showFullScreen();
    } else {
        host_.setWindowStates(window_states_);
    }
}

void VideoPlayer::attach(QVideoSink* output)
{
    if (output == nullptr || outputs_.contains(output)) {
        return;
    }

    outputs_.push_back(output);
    unseen_.stop();
    forgotten_.stop();

    if (frame_.isValid()) {
        output->setVideoFrame(frame_);
    }
}

void VideoPlayer::detach(QVideoSink* output)
{
    outputs_.removeIf([output](const QPointer<QVideoSink>& shown) { return shown == nullptr || shown == output; });

    if (outputs_.isEmpty() && !source_.item.isEmpty()) {
        unseen_.start();
    }
}

QString VideoPlayer::time_text(qint64 milliseconds)
{
    qint64 seconds = std::max<qint64>(0, milliseconds) / 1000;
    QString end = QStringLiteral("%1").arg(seconds % 60, 2, 10, QLatin1Char { '0' });
    qint64 hours = seconds / 3600;
    qint64 minutes = seconds / 60 % 60;

    return hours > 0 ? QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char { '0' }).arg(end)
                     : QStringLiteral("%1:%2").arg(minutes).arg(end);
}

} // namespace binguschat::ui
