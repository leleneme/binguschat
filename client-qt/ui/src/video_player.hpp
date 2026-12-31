// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QList>
#include <QMediaPlayer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtQmlIntegration>

#include <memory>

class QAudioOutput;
class QWindow;

namespace binguschat::core {
class MediaStream;
}

namespace binguschat::ui {

class Bridge;
class StreamDevice;

// A video attachment of a guild, or without an attachment ID, a video a link's preview names.
struct VideoSource {
    // Names the video among those in messages.
    QString item;
    QString origin;
    QString attachment_id;
    QString url;
};

// Plays one video of the messages at a time, downloading it as it plays.
class VideoPlayer : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ClientPage")

    // The video that is open, or empty.
    Q_PROPERTY(QString item READ item NOTIFY item_changed)
    Q_PROPERTY(bool playing READ playing NOTIFY state_changed)
    Q_PROPERTY(bool waiting READ waiting NOTIFY state_changed)
    Q_PROPERTY(QString error READ error NOTIFY state_changed)

    // In milliseconds; the duration is 0 until known.
    Q_PROPERTY(qint64 position READ position NOTIFY position_changed)
    Q_PROPERTY(qint64 duration READ duration NOTIFY position_changed)

    Q_PROPERTY(qreal volume READ volume WRITE set_volume NOTIFY sound_changed)
    Q_PROPERTY(bool muted READ muted WRITE set_muted NOTIFY sound_changed)
    Q_PROPERTY(bool full_screen READ full_screen WRITE set_full_screen NOTIFY full_screen_changed)

public:
    // `host` is the window a video fills the screen with.
    VideoPlayer(Bridge& bridge, QWindow& host, QObject* parent = nullptr);
    ~VideoPlayer() override;

    [[nodiscard]] QString item() const { return source_.item; }
    [[nodiscard]] bool playing() const noexcept { return playing_; }
    [[nodiscard]] bool waiting() const noexcept { return waiting_; }
    [[nodiscard]] QString error() const { return error_; }
    [[nodiscard]] qint64 position() const noexcept { return position_; }
    [[nodiscard]] qint64 duration() const noexcept { return duration_; }
    [[nodiscard]] qreal volume() const noexcept { return volume_; }
    void set_volume(qreal volume);
    [[nodiscard]] bool muted() const noexcept { return muted_; }
    void set_muted(bool muted);
    [[nodiscard]] bool full_screen() const noexcept { return full_screen_; }
    void set_full_screen(bool full_screen);

    // Plays another video, or pauses or resumes the one that is open.
    void activate(const VideoSource& source);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void stop();

    Q_INVOKABLE void seek(qint64 position);

    // Shows the video in a VideoOutput too. Without any left it pauses, and later stops.
    Q_INVOKABLE void attach(QVideoSink* output);
    Q_INVOKABLE void detach(QVideoSink* output);

    // As "1:05" or "1:02:03".
    Q_INVOKABLE static QString time_text(qint64 milliseconds);

signals:
    void item_changed();
    void state_changed();
    void position_changed();
    void sound_changed();
    void full_screen_changed();

private:
    void open(qint64 position);
    void close();
    void fail(const QString& reason);
    void set_state(bool playing, bool waiting);
    void status_changed(QMediaPlayer::MediaStatus status);
    void apply_sound();

    Bridge& bridge_;
    QWindow& host_;
    VideoSource source_;
    std::shared_ptr<core::MediaStream> stream_;
    std::unique_ptr<StreamDevice> device_;
    std::unique_ptr<QMediaPlayer> player_;
    QAudioOutput* audio_ = nullptr;
    QVideoSink sink_;
    QVideoFrame frame_;
    QList<QPointer<QVideoSink>> outputs_;

    // Playback that stands still is waiting for data.
    QTimer stall_;
    QTimer unseen_;
    QTimer forgotten_;

    bool playing_ = false;
    bool waiting_ = false;
    QString error_;
    qint64 position_ = 0;
    qint64 duration_ = 0;

    // Where to go on from once loaded.
    qint64 resume_at_ = 0;

    qreal volume_ = 1;
    bool muted_ = false;
    bool full_screen_ = false;
    Qt::WindowStates window_states_;
};

} // namespace binguschat::ui
