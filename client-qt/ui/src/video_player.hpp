// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "video_item.hpp"

#include <QAudioOutput>
#include <QList>
#include <QMediaPlayer>
#include <QObject>
#include <QPointer>
#include <QQuickView>
#include <QString>
#include <QTimer>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtQmlIntegration>

class QWindow;

namespace binguschat::ui {

class AttachmentPreviews;

// A video attachment, downloaded and then played from its file. Its message and the full screen window
// show the same playback.
class VideoPlayer : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ChannelTab")

    Q_PROPERTY(QString attachment_id READ attachment_id CONSTANT)

    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool can_save READ can_save NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY playing_changed)

    // In milliseconds, and as text: "0:12 / 1:34".
    Q_PROPERTY(qint64 position READ position NOTIFY position_changed)
    Q_PROPERTY(qint64 duration READ duration NOTIFY position_changed)
    Q_PROPERTY(QString time READ time NOTIFY position_changed)

    // From 0 to 1. Muting keeps the volume.
    Q_PROPERTY(double volume READ volume NOTIFY sound_changed)
    Q_PROPERTY(bool sound_muted READ sound_muted NOTIFY sound_changed)

    Q_PROPERTY(bool full_screen READ full_screen NOTIFY full_screen_changed)

public:
    VideoPlayer(AttachmentPreviews& previews, const QString& origin, const QString& attachment_id, const QString& filename, QObject* parent = nullptr);

    [[nodiscard]] const QString& attachment_id() const noexcept { return attachment_id_; }
    [[nodiscard]] const QString& filename() const noexcept { return filename_; }
    [[nodiscard]] const QString& file() const noexcept { return file_; }
    [[nodiscard]] bool loading() const noexcept { return loading_; }
    [[nodiscard]] const QString& error() const noexcept { return error_; }
    [[nodiscard]] bool can_save() const noexcept { return !file_.isEmpty(); }
    [[nodiscard]] bool playing() const;
    [[nodiscard]] qint64 position() const noexcept { return position_; }
    [[nodiscard]] qint64 duration() const;
    [[nodiscard]] QString time() const;
    [[nodiscard]] double volume() const;
    [[nodiscard]] bool sound_muted() const;
    [[nodiscard]] bool full_screen() const noexcept { return full_screen_; }
    void set_full_screen(bool full_screen);

    // Draws the video in `item` too, for as long as it exists.
    Q_INVOKABLE void attach_video(binguschat::ui::VideoItem* item);

    // Plays or pauses; after a failure, tries again.
    Q_INVOKABLE void toggle();

    Q_INVOKABLE void seek(qint64 position);
    Q_INVOKABLE void toggle_sound();
    Q_INVOKABLE void set_volume(double volume);
    Q_INVOKABLE void toggle_full_screen();
    Q_INVOKABLE void leave_full_screen();
    Q_INVOKABLE void save();

signals:
    void changed();
    void playing_changed();
    void position_changed();
    void sound_changed();
    void full_screen_changed();
    void full_screen_requested(bool full_screen);
    void save_requested();

private:
    void start();
    void load(const QString& file);
    void fail(const QString& message);
    void play();
    void pause();
    void apply_sound();
    void show_frame();
    void views_changed();

    AttachmentPreviews& previews_;
    QString origin_;
    QString attachment_id_;
    QString filename_;
    QString file_;
    QString error_;
    bool loading_ = true;

    // Whether it should play once it is loaded: not when it went out of sight meanwhile.
    bool wanted_ = true;

    QVideoSink sink_;
    QAudioOutput audio_;
    QMediaPlayer media_;
    qint64 position_ = 0;
    QTimer seek_timer_;

    // The last picture, for views made while the video is paused.
    QVideoFrame frame_;
    QList<QPointer<VideoItem>> views_;
    bool full_screen_ = false;
};

// A playing video filling a screen. It goes when full screen is left, and with its player.
class VideoWindow : public QQuickView {
    Q_OBJECT

public:
    // On the screen `near` is on. The window closes with `near`'s.
    static void show_video(VideoPlayer& player, QWindow& near);

    ~VideoWindow() override;

    VideoWindow(const VideoWindow&) = delete;
    VideoWindow& operator=(const VideoWindow&) = delete;
    VideoWindow(VideoWindow&&) = delete;
    VideoWindow& operator=(VideoWindow&&) = delete;

private:
    VideoWindow(VideoPlayer& player, QWindow& near);

    QPointer<VideoPlayer> player_;
    bool closing_ = false;
};

} // namespace binguschat::ui
