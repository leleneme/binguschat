// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QPointer>
#include <QString>
#include <QWidget>

class QSlider;
class QTimer;

namespace binguschat::ui {

class Bridge;
class IconButton;
class VideoFeeds;
class VideoTile;
class VoiceStore;

// The buttons over a watched screen: its sound's volume (the speaker mutes it), and the buttons
// asked for.
class ScreenControls : public QWidget {
    Q_OBJECT

public:
    ScreenControls(VoiceStore& voice, const QString& member_id, QWidget* parent);

    void show_buttons(bool pop_out, bool stop);
    void set_full_screen(bool full_screen);

signals:
    void pop_out_clicked();
    void full_screen_clicked();
    void stop_clicked();

private:
    void update_sound();

    VoiceStore& voice_;
    QString member_id_;

    IconButton* sound_ = nullptr;
    QSlider* volume_ = nullptr;
    IconButton* pop_out_ = nullptr;
    IconButton* full_screen_ = nullptr;
    IconButton* stop_ = nullptr;
};

// A watched screen in a window of its own: a small one that stays on top, or the whole screen. The
// controls show while the mouse moves over it. It closes when the screen is no longer watched.
class ScreenWindow : public QWidget {
    Q_OBJECT

public:
    // Shows the member's screen in its window, opening one if there is none, on the screen `near` is
    // on. The window closes with `near`'s.
    static void show_screen(Bridge& bridge, VoiceStore& voice, const QString& member_id, const QString& title, bool full_screen, QWidget* near);

    // Brings the member's window to the front, if it is open.
    static void raise_screen(const QString& member_id);

    ~ScreenWindow() override;

    ScreenWindow(const ScreenWindow&) = delete;
    ScreenWindow& operator=(const ScreenWindow&) = delete;
    ScreenWindow(ScreenWindow&&) = delete;
    ScreenWindow& operator=(ScreenWindow&&) = delete;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    ScreenWindow(Bridge& bridge, VoiceStore& voice, const QString& member_id, bool full_screen, QWidget* parent);

    void toggle_full_screen();
    void show_controls();
    void place_controls();

    Bridge& bridge_;
    QPointer<VoiceStore> voice_;
    QPointer<VideoFeeds> feeds_;
    QString member_id_;
    quint64 view_;

    // Opened full screen from the call: leaving full screen closes it.
    bool opened_full_screen_;

    VideoTile* video_ = nullptr;
    ScreenControls* controls_ = nullptr;
    QTimer* hide_timer_ = nullptr;
};

} // namespace binguschat::ui
