// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/core.hpp>

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWidget>

class QLabel;
class QPushButton;

namespace binguschat::ui {

class AvatarStore;
class Bridge;
class CallTile;
class GuildStore;
class IconButton;
class VideoFeeds;
class VoiceStore;

// A voice channel: a tile for everyone in it, showing their camera when it is on, a tile beside it
// for the screen they share, and the call's buttons. Clicking a tile pins it large above the others.
// Video is received only while the view is on screen, and others' screens only once the user chose
// to watch them.
class CallView : public QWidget {
    Q_OBJECT

public:
    // `view` numbers this view's watches apart from other views of the same call.
    CallView(Bridge& bridge, GuildStore& store, VoiceStore& voice, AvatarStore& avatars, quint64 view, QWidget* parent = nullptr);
    ~CallView() override;

    CallView(const CallView&) = delete;
    CallView& operator=(const CallView&) = delete;
    CallView(CallView&&) = delete;
    CallView& operator=(CallView&&) = delete;

    // Empty shows nothing.
    void show_channel(const QString& origin, const QString& channel_id);

    // The guild's members or channels changed.
    void refresh();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    [[nodiscard]] bool here() const;
    [[nodiscard]] QString self_id() const;
    [[nodiscard]] bool on_screen() const;

    void update_tiles();
    void update_controls();
    void update_videos();
    void layout_tiles();
    void place(const QRect& area, const QStringList& keys);
    void clicked(const QString& key);
    [[nodiscard]] CallTile* tile_for(const QString& key) const;
    void unwatch_all();

    Bridge& bridge_;
    GuildStore& store_;
    VoiceStore& voice_;
    AvatarStore& avatars_;
    QPointer<VideoFeeds> feeds_;
    quint64 view_;

    QString origin_;
    QString channel_id_;

    QWidget* grid_ = nullptr;
    QWidget* empty_ = nullptr;
    QLabel* empty_name_ = nullptr;
    QHash<QString, CallTile*> tiles_;
    QStringList order_;

    // The screens shared, by member.
    QHash<QString, CallTile*> screens_;
    QStringList screen_order_;

    // Every tile's key in order: a member's ID, then their screen's (SCREEN_KEY and the ID).
    QStringList keys_;
    QString pinned_;

    // The screens' titles, for their windows.
    QHash<QString, QString> screen_titles_;

    // The members whose cameras this view receives, at the quality asked for.
    QHash<QString, core::VideoQuality> watched_;
    QSet<QString> watched_screens_;
    bool previewing_ = false;
    bool previewing_screen_ = false;

    QPushButton* join_button_ = nullptr;
    IconButton* mute_button_ = nullptr;
    IconButton* camera_button_ = nullptr;
    IconButton* screen_button_ = nullptr;
    IconButton* leave_button_ = nullptr;
    QObject* filtered_window_ = nullptr;
};

} // namespace binguschat::ui
