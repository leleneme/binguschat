// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "video_item.hpp"

#include <binguschat/core/core.hpp>

#include <QAbstractListModel>
#include <QHash>
#include <QPointF>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class QWindow;

namespace binguschat::ui {

class AvatarStore;
class Bridge;
class GuildStore;
class VideoFeeds;
class VoiceStore;

// The tiles of a call in order: each member, then the screen they share, if any.
class CallTiles : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by CallScene")

    Q_PROPERTY(QStringList keys READ keys NOTIFY keys_changed)

public:
    enum class Screen {
        NONE,
        // Shared, not watched: a button offers it.
        OFFERED,
        WATCHED,
        // Watched in a window of its own.
        ELSEWHERE,
    };
    Q_ENUM(Screen)

    struct Tile {
        QString key;
        QString member_id;
        bool screen = false;
        QString name;
        QString avatar;
        bool muted = false;
        bool speaking = false;
        Screen screen_state = Screen::NONE;
        bool video = false;
        bool mirrored = false;
        double volume = 1;
        bool sound_muted = false;

        bool operator==(const Tile&) const = default;
    };

    enum Role {
        KEY = Qt::UserRole,
        MEMBER_ID,
        SCREEN,
        NAME,
        AVATAR,
        MUTED,
        SPEAKING,
        SCREEN_STATE,
        VIDEO,
        MIRRORED,
        VOLUME,
        SOUND_MUTED,
    };

    using QAbstractListModel::QAbstractListModel;

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    // Rows keep their place while their key stays, so the views over them do too.
    void set_tiles(const QList<Tile>& tiles);

    [[nodiscard]] const QList<Tile>& tiles() const noexcept { return tiles_; }
    [[nodiscard]] Tile* find(const QString& key);

    // Tells the views a tile found with find() changed.
    void changed(const QString& key);

    [[nodiscard]] QStringList keys() const;

signals:
    void keys_changed();

private:
    [[nodiscard]] qsizetype row_of(const QString& key) const;

    QList<Tile> tiles_;
};

// A voice channel for CallStage.qml: a tile for everyone in it, showing their camera when it is on,
// a tile beside it for the screen they share, and the call's buttons. Video is received only while
// the view is on screen, and others' screens only once the user chose to watch them.
class CallScene : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ChannelTab")

    Q_PROPERTY(binguschat::ui::CallTiles* tiles READ tiles CONSTANT)
    Q_PROPERTY(QString channel_name READ channel_name NOTIFY controls_changed)
    Q_PROPERTY(bool joined READ joined NOTIFY controls_changed)
    Q_PROPERTY(bool can_join READ can_join NOTIFY controls_changed)
    Q_PROPERTY(bool muted READ muted NOTIFY controls_changed)
    Q_PROPERTY(bool camera_on READ camera_on NOTIFY controls_changed)
    Q_PROPERTY(bool camera_allowed READ camera_allowed NOTIFY controls_changed)
    Q_PROPERTY(bool sharing READ sharing NOTIFY controls_changed)
    Q_PROPERTY(bool share_allowed READ share_allowed NOTIFY controls_changed)
    Q_PROPERTY(QString pinned READ pinned NOTIFY pinned_changed)

    // Whether anyone can see the scene: video is received only then. Set by the QML.
    Q_PROPERTY(bool on_screen READ on_screen WRITE set_on_screen NOTIFY on_screen_changed)

public:
    // `view` numbers this view's watches apart from other views of the same call. `host` is the
    // window the scene is shown in, for the windows it opens.
    CallScene(Bridge& bridge, GuildStore& store, VoiceStore& voice, AvatarStore& avatars, quint64 view, QWindow& host);
    ~CallScene() override;

    CallScene(const CallScene&) = delete;
    CallScene& operator=(const CallScene&) = delete;
    CallScene(CallScene&&) = delete;
    CallScene& operator=(CallScene&&) = delete;

    void show_channel(const QString& origin, const QString& channel_id);
    void refresh();

    [[nodiscard]] bool on_screen() const noexcept { return on_screen_; }
    void set_on_screen(bool on_screen);

    [[nodiscard]] CallTiles* tiles() noexcept { return &tiles_; }
    [[nodiscard]] QString channel_name() const;
    [[nodiscard]] bool joined() const;
    [[nodiscard]] bool can_join() const;
    [[nodiscard]] bool muted() const;
    [[nodiscard]] bool camera_on() const;
    [[nodiscard]] bool camera_allowed() const;
    [[nodiscard]] bool sharing() const;
    [[nodiscard]] bool share_allowed() const;
    [[nodiscard]] QString pinned() const { return pinned_; }

    Q_INVOKABLE void join();
    Q_INVOKABLE void toggle_muted();
    Q_INVOKABLE void toggle_camera();

    // Starts sharing the screen, or while sharing opens a menu to stop or change it; `position` is the
    // button's corner in the window.
    Q_INVOKABLE void share_screen(QPointF position);

    Q_INVOKABLE void leave();

    // A tile was clicked: it is pinned, or unpinned. A screen not watched yet is watched instead.
    Q_INVOKABLE void click(const QString& key);

    Q_INVOKABLE void watch_screen(const QString& member_id);
    Q_INVOKABLE void stop_watching(const QString& member_id);
    Q_INVOKABLE void pop_out(const QString& member_id, bool full_screen);
    Q_INVOKABLE void set_screen_volume(const QString& member_id, double volume);
    Q_INVOKABLE void toggle_screen_sound(const QString& member_id);

    // Each tile's video item, and its width in device pixels, which picks the quality received.
    Q_INVOKABLE void attach_video(const QString& key, binguschat::ui::VideoItem* item);
    Q_INVOKABLE void detach_video(const QString& key, binguschat::ui::VideoItem* item);
    Q_INVOKABLE void tile_resized(const QString& key, double pixels);

signals:
    void controls_changed();
    void pinned_changed();
    void on_screen_changed();

private:
    [[nodiscard]] QString self_id() const;
    [[nodiscard]] VideoItem* video_for(const QString& key) const;
    void show_video(const QString& key, bool shown);

    void update_tiles();
    void update_sound(const QString& member_id);
    void update_videos();
    void show_preview(core::VideoSource source);
    void unwatch(const QString& member_id, core::VideoSource source);
    void unwatch_all();

    Bridge& bridge_;
    GuildStore& store_;
    VoiceStore& voice_;
    AvatarStore& avatars_;
    QPointer<VideoFeeds> feeds_;
    quint64 view_;
    QWindow& host_;
    bool on_screen_ = false;

    QString origin_;
    QString channel_id_;

    CallTiles tiles_;
    QStringList members_;
    QStringList screens_;
    QString pinned_;

    QHash<QString, QString> screen_titles_;

    QHash<QString, QPointer<VideoItem>> videos_;
    QHash<QString, double> widths_;

    // The members whose cameras this view receives, at the quality asked for.
    QHash<QString, core::VideoQuality> watched_;
    QSet<QString> watched_screens_;
    bool previewing_ = false;
    bool previewing_screen_ = false;
};

} // namespace binguschat::ui
