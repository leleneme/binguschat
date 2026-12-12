// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "call_scene.hpp"

#include "avatar.hpp"
#include "bridge.hpp"
#include "camera_capture.hpp"
#include "guild_store.hpp"
#include "message_model.hpp"
#include "quick.hpp"
#include "screen_capture.hpp"
#include "screen_share_dialog.hpp"
#include "screen_view.hpp"
#include "video_feeds.hpp"
#include "video_item.hpp"
#include "voice_store.hpp"

#include <QWindow>

#include <utility>

namespace binguschat::ui {

namespace {

    const QString SCREEN_KEY = QStringLiteral("screen:");

    // The smallest layer that still looks sharp at the tile's width in device pixels.
    core::VideoQuality quality_for(double pixels)
    {
        if (pixels <= 400) {
            return core::VideoQuality::LOW;
        }

        return pixels <= 800 ? core::VideoQuality::MEDIUM : core::VideoQuality::HIGH;
    }

} // namespace

int CallTiles::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(tiles_.size());
}

QVariant CallTiles::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= tiles_.size()) {
        return { };
    }

    const Tile& tile = tiles_[index.row()];

    switch (role) {
    case KEY:
        return tile.key;
    case MEMBER_ID:
        return tile.member_id;
    case SCREEN:
        return tile.screen;
    case NAME:
        return tile.name;
    case AVATAR:
        return tile.avatar;
    case MUTED:
        return tile.muted;
    case SPEAKING:
        return tile.speaking;
    case SCREEN_STATE:
        return static_cast<int>(tile.screen_state);
    case VIDEO:
        return tile.video;
    case MIRRORED:
        return tile.mirrored;
    case VOLUME:
        return tile.volume;
    case SOUND_MUTED:
        return tile.sound_muted;
    default:
        return { };
    }
}

QHash<int, QByteArray> CallTiles::roleNames() const
{
    return {
        { KEY, "key" },
        { MEMBER_ID, "member_id" },
        { SCREEN, "screen" },
        { NAME, "name" },
        { AVATAR, "avatar" },
        { MUTED, "muted" },
        { SPEAKING, "speaking" },
        { SCREEN_STATE, "screen_state" },
        { VIDEO, "video" },
        { MIRRORED, "mirrored" },
        { VOLUME, "volume" },
        { SOUND_MUTED, "sound_muted" },
    };
}

void CallTiles::set_tiles(const QList<Tile>& tiles)
{
    QStringList before = this->keys();
    QSet<QString> keys;

    for (const Tile& tile : tiles) {
        keys.insert(tile.key);
    }

    for (auto row = tiles_.size() - 1; row >= 0; --row) {
        if (!keys.contains(tiles_[row].key)) {
            beginRemoveRows({ }, static_cast<int>(row), static_cast<int>(row));
            tiles_.removeAt(row);
            endRemoveRows();
        }
    }

    for (qsizetype row = 0; row < tiles.size(); ++row) {
        const Tile& tile = tiles[row];
        auto at = static_cast<int>(row);

        if (row < tiles_.size() && tiles_[row].key == tile.key) {
            if (tiles_[row] != tile) {
                tiles_[row] = tile;
                emit dataChanged(index(at), index(at));
            }

            continue;
        }

        qsizetype found = row_of(tile.key);

        if (found < 0) {
            beginInsertRows({ }, at, at);
            tiles_.insert(row, tile);
            endInsertRows();
            continue;
        }

        beginMoveRows({ }, static_cast<int>(found), static_cast<int>(found), { }, at);
        tiles_.move(found, row);
        endMoveRows();

        if (tiles_[row] != tile) {
            tiles_[row] = tile;
            emit dataChanged(index(at), index(at));
        }
    }

    if (this->keys() != before) {
        emit keys_changed();
    }
}

QStringList CallTiles::keys() const
{
    QStringList keys;

    for (const Tile& tile : tiles_) {
        keys.push_back(tile.key);
    }

    return keys;
}

CallTiles::Tile* CallTiles::find(const QString& key)
{
    qsizetype row = row_of(key);
    return row < 0 ? nullptr : &tiles_[row];
}

void CallTiles::changed(const QString& key)
{
    qsizetype row = row_of(key);

    if (row >= 0) {
        emit dataChanged(index(static_cast<int>(row)), index(static_cast<int>(row)));
    }
}

qsizetype CallTiles::row_of(const QString& key) const
{
    for (qsizetype row = 0; row < tiles_.size(); ++row) {
        if (tiles_[row].key == key) {
            return row;
        }
    }

    return -1;
}

CallScene::CallScene(Bridge& bridge, GuildStore& store, VoiceStore& voice, AvatarStore& avatars, quint64 view, QWindow& host)
    : QObject { &host }
    , bridge_ { bridge }
    , store_ { store }
    , voice_ { voice }
    , avatars_ { avatars }
    , feeds_ { &voice.feeds() }
    , view_ { view }
    , host_ { host }
{
    connect(&voice_, &VoiceStore::states_changed, this, [this](const QString& origin) {
        if (origin == origin_) {
            update_tiles();
        }
    });

    connect(&voice_, &VoiceStore::call_changed, this, [this] {
        update_tiles();
        emit controls_changed();
    });

    connect(&voice_, &VoiceStore::speakers_changed, this, [this] {
        for (const QString& id : std::as_const(members_)) {
            CallTiles::Tile* tile = tiles_.find(id);

            if (tile != nullptr && tile->speaking != voice_.speaking(id)) {
                tile->speaking = voice_.speaking(id);
                tiles_.changed(id);
            }
        }
    });

    connect(&voice_, &VoiceStore::camera_changed, this, [this] {
        emit controls_changed();
        update_videos();
    });

    connect(&voice_, &VoiceStore::screen_changed, this, [this] {
        emit controls_changed();
        update_tiles();
    });

    connect(&voice_, &VoiceStore::video_tracks_changed, this, &CallScene::update_tiles);
    connect(&voice_, &VoiceStore::watched_screens_changed, this, &CallScene::update_tiles);
    connect(&voice_, &VoiceStore::screen_sound_changed, this, &CallScene::update_sound);
    connect(&avatars_, &AvatarStore::changed, this, &CallScene::update_tiles);

    connect(feeds_, &VideoFeeds::frame_arrived, this, [this](const QString& member_id, core::VideoSource source) {
        bool screen = source == core::VideoSource::SCREEN;
        bool watched = screen ? watched_screens_.contains(member_id) : watched_.contains(member_id);
        QString key = screen ? SCREEN_KEY + member_id : member_id;

        if (!watched) {
            return;
        }

        if (VideoItem* video = video_for(key)) {
            video->show_frame(feeds_->frame(member_id, source));
        }

        show_video(key, true);
    });

    connect(&voice_.screen_capture(), &VideoCapture::frame_changed, this, [this] {
        QVideoFrame frame = voice_.screen_capture().frame();
        QString key = SCREEN_KEY + self_id();

        if (!previewing_screen_ || !frame.isValid()) {
            return;
        }

        if (VideoItem* video = video_for(key)) {
            video->show_frame(frame);
        }

        show_video(key, true);
    });

    // Taking the newest frame asks for the next one, so it is taken even when not shown.
    connect(&voice_.capture(), &CameraCapture::frame_changed, this, [this] {
        QVideoFrame frame = voice_.capture().frame();
        QString key = self_id();

        if (!previewing_ || !frame.isValid()) {
            return;
        }

        if (VideoItem* video = video_for(key)) {
            video->show_frame(frame);
        }

        show_video(key, true);
    });
}

CallScene::~CallScene()
{
    unwatch_all();
}

void CallScene::show_channel(const QString& origin, const QString& channel_id)
{
    if (origin == origin_ && channel_id == channel_id_) {
        return;
    }

    unwatch_all();
    tiles_.set_tiles({ });
    members_.clear();
    screens_.clear();

    if (!pinned_.isEmpty()) {
        pinned_.clear();
        emit pinned_changed();
    }

    origin_ = origin;
    channel_id_ = channel_id;
    refresh();
}

void CallScene::refresh()
{
    update_tiles();
    emit controls_changed();
}

void CallScene::set_on_screen(bool on_screen)
{
    if (on_screen_ != on_screen) {
        on_screen_ = on_screen;
        update_videos();
        emit on_screen_changed();
    }
}

QString CallScene::channel_name() const
{
    const core::Channel* channel = find_channel(store_.find(origin_), channel_id_);
    return channel != nullptr ? QString::fromStdString(channel->name) : QString { };
}

bool CallScene::joined() const
{
    return !channel_id_.isEmpty() && voice_.in_channel(origin_, channel_id_);
}

bool CallScene::can_join() const
{
    return !joined() && find_channel(store_.find(origin_), channel_id_) != nullptr;
}

bool CallScene::muted() const
{
    return voice_.muted() || voice_.deafened();
}

bool CallScene::camera_on() const
{
    return voice_.camera() != core::LocalVideoState::OFF;
}

bool CallScene::camera_allowed() const
{
    const core::Channel* channel = find_channel(store_.find(origin_), channel_id_);
    return channel != nullptr && channel->permissions.video;
}

bool CallScene::sharing() const
{
    return voice_.screen() != core::LocalVideoState::OFF;
}

bool CallScene::share_allowed() const
{
    const core::Channel* channel = find_channel(store_.find(origin_), channel_id_);
    return channel != nullptr && channel->permissions.stream;
}

void CallScene::join()
{
    voice_.join(origin_, channel_id_);
}

void CallScene::toggle_muted()
{
    voice_.toggle_muted();
}

void CallScene::toggle_camera()
{
    voice_.toggle_camera();
}

void CallScene::share_screen(QPointF position)
{
    ScreenShareDialog::toggle(voice_, &host_, this, host_.mapToGlobal(position.toPoint()));
}

void CallScene::leave()
{
    voice_.leave();
}

void CallScene::click(const QString& key)
{
    if (key.startsWith(SCREEN_KEY)) {
        QString id = key.mid(SCREEN_KEY.size());

        if (id != self_id() && !voice_.watching_screen(id)) {
            voice_.set_watching_screen(id, true);
            return;
        }

        if (voice_.screen_in_window(id)) {
            ScreenWindow::raise_screen(id);
            return;
        }
    }

    pinned_ = pinned_ == key ? QString { } : key;
    emit pinned_changed();
}

void CallScene::watch_screen(const QString& member_id)
{
    voice_.set_watching_screen(member_id, true);
}

void CallScene::stop_watching(const QString& member_id)
{
    voice_.set_watching_screen(member_id, false);
}

void CallScene::pop_out(const QString& member_id, bool full_screen)
{
    ScreenWindow::show_screen(bridge_, voice_, member_id, screen_titles_.value(member_id), full_screen, &host_);
}

void CallScene::set_screen_volume(const QString& member_id, double volume)
{
    voice_.set_screen_sound(member_id, { static_cast<float>(volume), false });
}

void CallScene::toggle_screen_sound(const QString& member_id)
{
    VoiceStore::ScreenSound sound = voice_.screen_sound(member_id);
    sound.muted = !sound.muted;

    // Unmuting at no volume would still be silent.
    if (!sound.muted && sound.volume < 0.005F) {
        sound.volume = 1;
    }

    voice_.set_screen_sound(member_id, sound);
}

void CallScene::attach_video(const QString& key, VideoItem* item)
{
    if (item == nullptr) {
        return;
    }

    videos_.insert(key, item);

    // A new item shows the newest frame without waiting for the next.
    QString self = self_id();
    bool screen = key.startsWith(SCREEN_KEY);
    QString id = screen ? key.mid(SCREEN_KEY.size()) : key;

    if (id == self) {
        QVideoFrame frame = screen ? voice_.screen_capture().frame() : voice_.capture().frame();

        if ((screen ? previewing_screen_ : previewing_) && frame.isValid()) {
            item->show_frame(frame);
        }

        return;
    }

    core::VideoSource source = screen ? core::VideoSource::SCREEN : core::VideoSource::CAMERA;
    bool watched = screen ? watched_screens_.contains(id) : watched_.contains(id);

    if (auto frame = feeds_->frame(id, source); watched && frame) {
        item->show_frame(std::move(frame));
    }
}

void CallScene::detach_video(const QString& key, VideoItem* item)
{
    if (videos_.value(key) == item) {
        videos_.remove(key);
    }
}

void CallScene::tile_resized(const QString& key, double pixels)
{
    widths_.insert(key, pixels);

    if (watched_.contains(key) && watched_.value(key) != quality_for(pixels)) {
        update_videos();
    }
}

QString CallScene::self_id() const
{
    const GuildEntry* guild = store_.find(origin_);
    return guild != nullptr && guild->state ? QString::fromStdString(guild->state->self.id) : QString { };
}

VideoItem* CallScene::video_for(const QString& key) const
{
    return videos_.value(key);
}

void CallScene::show_video(const QString& key, bool shown)
{
    CallTiles::Tile* tile = tiles_.find(key);

    if (tile != nullptr && tile->video != shown) {
        tile->video = shown;
        tiles_.changed(key);
    }
}

void CallScene::update_tiles()
{
    const GuildEntry* guild = store_.find(origin_);
    const core::GuildState* state = guild != nullptr && guild->state ? guild->state.get() : nullptr;
    QString self = self_id();
    bool here = joined();

    QStringList members;
    QHash<QString, const VoiceMemberState*> voices;

    if (here && !self.isEmpty()) {
        members.push_back(self);
    }

    if (!channel_id_.isEmpty()) {
        for (const VoiceMemberState& voice : voice_.states(origin_)) {
            if (voice.channel_id != channel_id_) {
                continue;
            }

            voices.insert(voice.member_id, &voice);

            if (voice.member_id != self || !here) {
                members.removeAll(voice.member_id);
                members.push_back(voice.member_id);
            }
        }
    }

    QList<CallTiles::Tile> tiles;

    for (const QString& id : std::as_const(members)) {
        const core::Member* member = find_member(state, id.toStdString());
        QString name = member != nullptr ? member_name(*member) : id.left(8);
        QString file = member != nullptr && member->avatar ? avatars_.file(QString::fromStdString(member->issuer), QString::fromStdString(*member->avatar)) : QString { };

        const VoiceMemberState* voice = voices.value(id);
        bool muted = id == self && here ? voice_.muted() || voice_.deafened() : voice != nullptr && (voice->self_mute || voice->self_deaf || voice->server_mute);

        const CallTiles::Tile* old = tiles_.find(id);

        tiles.push_back({
            .key = id,
            .member_id = id,
            .name = name,
            .avatar = avatar_url(file, name, id),
            .muted = muted,
            .speaking = voice_.speaking(id),
            .video = old != nullptr && old->video,
            .mirrored = id == self,
        });

        bool sharing = id == self ? voice_.screen() != core::LocalVideoState::OFF : voice_.video_track(id, core::VideoSource::SCREEN) != nullptr;

        if (!here || !sharing) {
            continue;
        }

        QString key = SCREEN_KEY + id;
        QString title = tr("%1's screen").arg(name);
        screen_titles_.insert(id, title);

        CallTiles::Screen screen = CallTiles::Screen::NONE;

        if (id != self) {
            screen = !voice_.watching_screen(id) ? CallTiles::Screen::OFFERED
                : voice_.screen_in_window(id)    ? CallTiles::Screen::ELSEWHERE
                                                 : CallTiles::Screen::WATCHED;
        }

        VoiceStore::ScreenSound sound = voice_.screen_sound(id);
        const CallTiles::Tile* old_screen = tiles_.find(key);

        tiles.push_back({
            .key = key,
            .member_id = id,
            .screen = true,
            .name = title,
            .avatar = avatar_url(file, name, id),
            .screen_state = screen,
            .video = old_screen != nullptr && old_screen->video,
            .volume = static_cast<double>(sound.volume),
            .sound_muted = sound.muted,
        });
    }

    QStringList screens;

    for (const CallTiles::Tile& tile : std::as_const(tiles)) {
        if (tile.screen) {
            screens.push_back(tile.member_id);
        }
    }

    for (const QString& id : std::as_const(members_)) {
        if (!members.contains(id) && watched_.remove(id)) {
            bridge_.unwatch_video(view_, id, core::VideoSource::CAMERA);
            feeds_->release(id, core::VideoSource::CAMERA);
        }
    }

    for (const QString& id : std::as_const(screens_)) {
        if (!screens.contains(id) && watched_screens_.remove(id)) {
            bridge_.unwatch_video(view_, id, core::VideoSource::SCREEN);
            feeds_->release(id, core::VideoSource::SCREEN);
        }
    }

    members_ = members;
    screens_ = screens;
    tiles_.set_tiles(tiles);

    if (!pinned_.isEmpty() && tiles_.find(pinned_) == nullptr) {
        pinned_.clear();
        emit pinned_changed();
    }

    update_videos();
}

void CallScene::update_sound(const QString& member_id)
{
    QString key = SCREEN_KEY + member_id;
    CallTiles::Tile* tile = tiles_.find(key);

    if (tile == nullptr) {
        return;
    }

    VoiceStore::ScreenSound sound = voice_.screen_sound(member_id);
    tile->volume = static_cast<double>(sound.volume);
    tile->sound_muted = sound.muted;
    tiles_.changed(key);
}

void CallScene::update_videos()
{
    bool active = on_screen_ && joined();
    QString self = self_id();
    QHash<QString, core::VideoQuality> wanted;
    QSet<QString> wanted_screens;

    // Screens first: the user chose to watch them. Those in a window of their own are watched there.
    if (active) {
        for (const QString& id : std::as_const(screens_)) {
            const VideoTrackInfo* track = voice_.video_track(id, core::VideoSource::SCREEN);
            bool chosen = voice_.watching_screen(id) && !voice_.screen_in_window(id);

            if (id != self && chosen && track != nullptr && !track->muted && std::cmp_less(wanted_screens.size(), core::MAX_WATCHED_VIDEOS)) {
                wanted_screens.insert(id);
            }
        }
    }

    for (auto watch = watched_screens_.begin(); watch != watched_screens_.end();) {
        if (wanted_screens.contains(*watch)) {
            ++watch;
            continue;
        }

        bridge_.unwatch_video(view_, *watch, core::VideoSource::SCREEN);
        feeds_->release(*watch, core::VideoSource::SCREEN);
        show_video(SCREEN_KEY + *watch, false);
        watch = watched_screens_.erase(watch);
    }

    for (const QString& id : std::as_const(wanted_screens)) {
        if (!watched_screens_.contains(id)) {
            feeds_->hold(id, core::VideoSource::SCREEN);
            watched_screens_.insert(id);
            bridge_.watch_video(view_, id, core::VideoSource::SCREEN, core::VideoQuality::HIGH);
        }
    }

    if (active) {
        for (const QString& id : std::as_const(members_)) {
            const VideoTrackInfo* track = voice_.video_track(id, core::VideoSource::CAMERA);

            if (id != self && track != nullptr && !track->muted && std::cmp_less(wanted.size() + wanted_screens.size(), core::MAX_WATCHED_VIDEOS)) {
                wanted.insert(id, quality_for(widths_.value(id)));
            }
        }
    }

    for (auto watch = watched_.begin(); watch != watched_.end();) {
        if (wanted.contains(watch.key())) {
            ++watch;
            continue;
        }

        bridge_.unwatch_video(view_, watch.key(), core::VideoSource::CAMERA);
        feeds_->release(watch.key(), core::VideoSource::CAMERA);
        show_video(watch.key(), false);
        watch = watched_.erase(watch);
    }

    for (auto [id, quality] : wanted.asKeyValueRange()) {
        auto watch = watched_.find(id);

        if (watch != watched_.end() && *watch == quality) {
            continue;
        }

        if (watch == watched_.end()) {
            feeds_->hold(id, core::VideoSource::CAMERA);
            watched_.insert(id, quality);
        } else {
            *watch = quality;
        }

        bridge_.watch_video(view_, id, core::VideoSource::CAMERA, quality);
    }

    QString own_screen = SCREEN_KEY + self;
    previewing_screen_ = active && voice_.screen() != core::LocalVideoState::OFF;

    if (!previewing_screen_) {
        show_video(own_screen, false);
    } else if (CallTiles::Tile* tile = tiles_.find(own_screen); tile != nullptr && !tile->video) {
        QVideoFrame frame = voice_.screen_capture().frame();

        if (frame.isValid()) {
            if (VideoItem* video = video_for(own_screen)) {
                video->show_frame(frame);
            }

            show_video(own_screen, true);
        }
    }

    previewing_ = active && voice_.camera() != core::LocalVideoState::OFF;

    if (!previewing_) {
        show_video(self, false);
    } else if (CallTiles::Tile* tile = tiles_.find(self); tile != nullptr && !tile->video) {
        QVideoFrame frame = voice_.capture().frame();

        if (frame.isValid()) {
            if (VideoItem* video = video_for(self)) {
                video->show_frame(frame);
            }

            show_video(self, true);
        }
    }
}

void CallScene::unwatch_all()
{
    // The voice store may be gone already when the window closes.
    for (const QString& id : watched_.keys()) {
        bridge_.unwatch_video(view_, id, core::VideoSource::CAMERA);

        if (feeds_ != nullptr) {
            feeds_->release(id, core::VideoSource::CAMERA);
        }
    }

    for (const QString& id : std::as_const(watched_screens_)) {
        bridge_.unwatch_video(view_, id, core::VideoSource::SCREEN);

        if (feeds_ != nullptr) {
            feeds_->release(id, core::VideoSource::SCREEN);
        }
    }

    watched_.clear();
    watched_screens_.clear();
    previewing_ = false;
    previewing_screen_ = false;
}

} // namespace binguschat::ui
