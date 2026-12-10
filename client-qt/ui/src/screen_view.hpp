// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "video_item.hpp"

#include <QObject>
#include <QPointer>
#include <QQuickView>
#include <QString>
#include <QtQmlIntegration>

class QWindow;

namespace binguschat::ui {

class Bridge;
class VideoFeeds;
class VoiceStore;

// What a popped-out screen's QML shows and does: the screen's frames, its sound, and full screen.
class ScreenWatch : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ScreenWindow")

    Q_PROPERTY(double volume READ volume NOTIFY sound_changed)
    Q_PROPERTY(bool sound_muted READ sound_muted NOTIFY sound_changed)
    Q_PROPERTY(bool full_screen READ full_screen NOTIFY full_screen_changed)

public:
    ScreenWatch(VoiceStore& voice, const QString& member_id, QObject* parent);

    [[nodiscard]] double volume() const;
    [[nodiscard]] bool sound_muted() const;
    [[nodiscard]] bool full_screen() const noexcept { return full_screen_; }
    void set_full_screen(bool full_screen);

    // The item the screen's frames are drawn in.
    [[nodiscard]] VideoItem* video() const { return video_; }

    Q_INVOKABLE void attach_video(binguschat::ui::VideoItem* item);
    Q_INVOKABLE void toggle_sound();
    Q_INVOKABLE void set_volume(double volume);
    Q_INVOKABLE void toggle_full_screen();
    Q_INVOKABLE void leave_full_screen();

signals:
    void sound_changed();
    void full_screen_changed();
    void full_screen_requested(bool full_screen);
    void video_attached();

private:
    QPointer<VoiceStore> voice_;
    QString member_id_;
    QPointer<VideoItem> video_;
    bool full_screen_ = false;
};

// A watched screen in a window of its own: a small one that stays on top, or the whole screen. The
// controls show while the mouse moves over it. It closes when the screen is no longer watched.
class ScreenWindow : public QQuickView {
    Q_OBJECT

public:
    // Shows the member's screen in its window, opening one if there is none, on the screen `near` is
    // on. The window closes with `near`'s.
    static void show_screen(Bridge& bridge, VoiceStore& voice, const QString& member_id, const QString& title, bool full_screen, QWindow* near);

    // Brings the member's window to the front, if it is open.
    static void raise_screen(const QString& member_id);

    ~ScreenWindow() override;

    ScreenWindow(const ScreenWindow&) = delete;
    ScreenWindow& operator=(const ScreenWindow&) = delete;
    ScreenWindow(ScreenWindow&&) = delete;
    ScreenWindow& operator=(ScreenWindow&&) = delete;

private:
    ScreenWindow(Bridge& bridge, VoiceStore& voice, const QString& member_id, bool full_screen);

    void show_frame();

    Bridge& bridge_;
    QPointer<VoiceStore> voice_;
    QPointer<VideoFeeds> feeds_;
    QString member_id_;
    quint64 view_;

    // Opened full screen from the call: leaving full screen closes it.
    bool opened_full_screen_;

    ScreenWatch* watch_;
    bool closing_ = false;
};

} // namespace binguschat::ui
