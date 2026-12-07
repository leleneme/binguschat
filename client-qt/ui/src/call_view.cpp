// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "call_view.hpp"

#include "avatar.hpp"
#include "bridge.hpp"
#include "camera_capture.hpp"
#include "screen_capture.hpp"
#include "screen_share_dialog.hpp"
#include "screen_view.hpp"
#include "guild_store.hpp"
#include "icons.hpp"
#include "message_model.hpp"
#include "settings_common.hpp"
#include "style.hpp"
#include "video_feeds.hpp"
#include "video_tile.hpp"
#include "voice_store.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace binguschat::ui {

namespace {

    constexpr int TILE_GAP = 8;
    constexpr int GRID_MARGIN = 16;
    constexpr int RING = 3;
    constexpr double TILE_RADIUS = 8;
    constexpr int CONTROL_ICON_SIDE = 20;
    constexpr QSize CONTROL_SIZE { 48, 40 };
    const QString SCREEN_KEY = QStringLiteral("screen:");

    // The smallest layer that still looks sharp at the tile's width in device pixels.
    core::VideoQuality quality_for(const QWidget& tile)
    {
        double width = tile.width() * tile.devicePixelRatioF();

        if (width <= 400) {
            return core::VideoQuality::LOW;
        }

        return width <= 800 ? core::VideoQuality::MEDIUM : core::VideoQuality::HIGH;
    }

} // namespace

// One person in the call: their camera, or their avatar while it is off. Or the screen they share,
// which shows only once watched.
class CallTile : public QWidget {
public:
    enum class Screen {
        NONE,
        // Shared, not watched: a button offers it.
        OFFERED,
        WATCHED,
        // Watched in a window of its own.
        ELSEWHERE,
    };

    std::function<void()> clicked;
    std::function<void()> watch_clicked;

    explicit CallTile(QWidget* parent)
        : QWidget { parent }
        , video_ { new VideoTile { this } }
        , badge_ { new QWidget { this } }
        , muted_icon_ { new QLabel { badge_ } }
        , name_ { new QLabel { badge_ } }
    {
        video_->hide();

        badge_->setObjectName("call_tile_badge");
        badge_->setAttribute(Qt::WA_StyledBackground);
        name_->setObjectName("call_tile_name");

        auto* layout = new QHBoxLayout { badge_ };
        layout->setContentsMargins(6, 2, 8, 2);
        layout->setSpacing(4);
        layout->addWidget(muted_icon_);
        layout->addWidget(name_);
    }

    [[nodiscard]] VideoTile* video() const noexcept { return video_; }

    // Shown over a watched screen while the mouse is over it.
    void set_controls(ScreenControls* controls)
    {
        controls_ = controls;
        controls_->hide();
    }

    void set_screen(Screen screen)
    {
        if (screen_ == screen) {
            return;
        }

        screen_ = screen;

        if (screen != Screen::NONE && prompt_ == nullptr) {
            build_prompt();
        }

        if (prompt_ != nullptr) {
            prompt_->setVisible(screen == Screen::OFFERED || screen == Screen::ELSEWHERE);
            watch_->setVisible(screen == Screen::OFFERED);
            prompt_text_->setText(screen == Screen::OFFERED ? CallView::tr("Sharing their screen") : CallView::tr("Watching in another window"));
        }

        if (controls_ != nullptr) {
            controls_->setVisible(screen == Screen::WATCHED && underMouse());
        }

        place_overlays();
        update();
    }

    void set_member(const QString& name, const QString& key, const QString& avatar, bool muted, bool speaking)
    {
        bool changed = name != name_text_ || key != key_ || avatar != avatar_ || muted != muted_ || speaking != speaking_;

        name_text_ = name;
        key_ = key;
        avatar_ = avatar;
        muted_ = muted;
        speaking_ = speaking;

        if (!changed) {
            return;
        }

        muted_icon_->setVisible(muted);

        if (muted) {
            muted_icon_->setPixmap(feather_pixmap(QStringLiteral("mic-off"), 14, Qt::white, devicePixelRatioF()));
        }

        place_badge();
        update();
    }

    void set_speaking(bool speaking)
    {
        if (speaking_ != speaking) {
            speaking_ = speaking;
            update();
        }
    }

    void show_video(bool shown)
    {
        if (video_->isVisible() != shown) {
            video_->setVisible(shown);
            badge_->raise();
            update();
        }
    }

protected:
    void resizeEvent(QResizeEvent*) override
    {
        video_->setGeometry(rect().adjusted(RING, RING, -RING, -RING));
        place_badge();
        place_overlays();
    }

    void enterEvent(QEnterEvent*) override
    {
        if (controls_ != nullptr && screen_ == Screen::WATCHED) {
            controls_->show();
            controls_->raise();
        }
    }

    void leaveEvent(QEvent*) override
    {
        if (controls_ != nullptr) {
            controls_->hide();
        }
    }

    // Taking the press, which the video passes on, makes the release come here.
    void mousePressEvent(QMouseEvent* event) override
    {
        event->setAccepted(event->button() == Qt::LeftButton);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()) && clicked) {
            clicked();
        }
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter { this };
        painter.setRenderHint(QPainter::Antialiasing);

        QRectF inner = QRectF { rect() }.adjusted(RING, RING, -RING, -RING);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor { 24, 24, 27 });
        painter.drawRoundedRect(inner, TILE_RADIUS, TILE_RADIUS);

        if (!video_->isVisible()) {
            bool prompted = prompt_ != nullptr && prompt_->isVisible();
            int side = static_cast<int>(std::clamp(inner.height() * (prompted ? 0.28 : 0.4), 24.0, 112.0));
            double middle = prompted ? prompt_->y() - 8 - side / 2.0 : inner.center().y();
            QRectF avatar { inner.center().x() - side / 2.0, middle - side / 2.0, static_cast<double>(side), static_cast<double>(side) };
            paint_avatar(painter, avatar, avatar_pixmap(avatar_, side, devicePixelRatioF()), name_text_, key_);
        }

        if (speaking_) {
            painter.setPen(QPen { online_color(), RING - 0.5 });
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF { rect() }.adjusted(1.5, 1.5, -1.5, -1.5), TILE_RADIUS + 2, TILE_RADIUS + 2);
        }
    }

private:
    void build_prompt()
    {
        prompt_ = new QWidget { this };
        prompt_text_ = new QLabel { prompt_ };
        prompt_text_->setObjectName("call_tile_name");
        prompt_text_->setAlignment(Qt::AlignCenter);

        watch_ = new QPushButton { CallView::tr("Watch Stream"), prompt_ };
        watch_->setObjectName("call_watch");

        auto* layout = new QVBoxLayout { prompt_ };
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(6);
        layout->addWidget(prompt_text_);
        layout->addWidget(watch_, 0, Qt::AlignHCenter);

        QObject::connect(watch_, &QPushButton::clicked, prompt_, [this] {
            if (watch_clicked) {
                watch_clicked();
            }
        });
    }

    // The prompt sits below the middle, under the avatar; the controls at the bottom right.
    void place_overlays()
    {
        QRect inner = rect().adjusted(RING, RING, -RING, -RING);

        if (prompt_ != nullptr) {
            // Small tiles, in the strip below a pinned one, keep only the button.
            prompt_text_->setVisible(inner.height() >= 150);
            prompt_->adjustSize();
            prompt_->move(inner.center().x() - prompt_->width() / 2, inner.center().y() + 4);
            prompt_->raise();
        }

        if (controls_ != nullptr) {
            controls_->adjustSize();
            controls_->move(inner.right() - controls_->width() - 6, inner.bottom() - controls_->height() - 5);
            controls_->raise();
        }
    }

    void place_badge()
    {
        QRect inner = rect().adjusted(RING, RING, -RING, -RING);
        int room = std::max(0, inner.width() - 16 - (muted_ ? 18 : 0) - 14);

        name_->setText(name_->fontMetrics().elidedText(name_text_, Qt::ElideRight, room));
        badge_->adjustSize();
        badge_->move(inner.left() + 8, inner.bottom() - badge_->height() - 7);
        badge_->raise();
    }

    VideoTile* video_;
    QWidget* badge_;
    QLabel* muted_icon_;
    QLabel* name_;
    QWidget* prompt_ = nullptr;
    QLabel* prompt_text_ = nullptr;
    QPushButton* watch_ = nullptr;
    ScreenControls* controls_ = nullptr;
    Screen screen_ = Screen::NONE;

    QString name_text_;
    QString key_;
    QString avatar_;
    bool muted_ = false;
    bool speaking_ = false;
};

CallView::CallView(Bridge& bridge, GuildStore& store, VoiceStore& voice, AvatarStore& avatars, quint64 view, QWidget* parent)
    : QWidget { parent }
    , bridge_ { bridge }
    , store_ { store }
    , voice_ { voice }
    , avatars_ { avatars }
    , feeds_ { &voice.feeds() }
    , view_ { view }
{
    setObjectName("call_view");

    grid_ = new QWidget { this };
    grid_->installEventFilter(this);

    empty_ = new QWidget { grid_ };
    empty_->hide();

    empty_name_ = new QLabel { empty_ };
    empty_name_->setFont(bold_font(scaled_font(font(), 1.5)));
    empty_name_->setAlignment(Qt::AlignCenter);

    QLabel* nobody = muted_label(tr("No one is here yet."), empty_);
    nobody->setAlignment(Qt::AlignCenter);

    auto* empty_layout = new QVBoxLayout { empty_ };
    empty_layout->setContentsMargins(0, 0, 0, 0);
    empty_layout->setSpacing(4);
    empty_layout->addStretch();
    empty_layout->addWidget(empty_name_);
    empty_layout->addWidget(nobody);
    empty_layout->addStretch();

    join_button_ = new QPushButton { tr("Join Voice"), this };
    join_button_->setObjectName("call_join");
    join_button_->setDefault(true);

    mute_button_ = new IconButton { QStringLiteral("mic"), this };
    mute_button_->setObjectName("call_view_mute");
    mute_button_->setCheckable(true);

    camera_button_ = new IconButton { QStringLiteral("video-off"), this };
    camera_button_->setObjectName("call_view_camera");
    camera_button_->setCheckable(true);

    screen_button_ = new IconButton { QStringLiteral("monitor"), this };
    screen_button_->setObjectName("call_view_screen");
    screen_button_->setCheckable(true);

    leave_button_ = new IconButton { QStringLiteral("phone-off"), this };
    leave_button_->setObjectName("call_view_leave");
    leave_button_->setToolTip(tr("Disconnect"));

    for (IconButton* button : { mute_button_, camera_button_, screen_button_, leave_button_ }) {
        button->set_icon_side(CONTROL_ICON_SIDE);
        button->setFixedSize(CONTROL_SIZE);
    }

    auto* controls = new QHBoxLayout;
    controls->setContentsMargins(0, 8, 0, 12);
    controls->setSpacing(8);
    controls->addStretch();
    controls->addWidget(join_button_);
    controls->addWidget(mute_button_);
    controls->addWidget(camera_button_);
    controls->addWidget(screen_button_);
    controls->addWidget(leave_button_);
    controls->addStretch();

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(grid_, 1);
    layout->addLayout(controls);

    connect(join_button_, &QPushButton::clicked, this, [this] { voice_.join(origin_, channel_id_); });
    connect(mute_button_, &QToolButton::clicked, &voice_, &VoiceStore::toggle_muted);
    connect(camera_button_, &QToolButton::clicked, &voice_, &VoiceStore::toggle_camera);
    connect(screen_button_, &QToolButton::clicked, this, [this] { ScreenShareDialog::toggle(voice_, window()); });
    connect(leave_button_, &QToolButton::clicked, &voice_, &VoiceStore::leave);

    connect(&voice_, &VoiceStore::states_changed, this, [this](const QString& origin) {
        if (origin == origin_) {
            update_tiles();
        }
    });

    connect(&voice_, &VoiceStore::call_changed, this, [this] {
        update_tiles();
        update_controls();
    });

    connect(&voice_, &VoiceStore::speakers_changed, this, [this] {
        for (auto [id, tile] : tiles_.asKeyValueRange()) {
            tile->set_speaking(voice_.speaking(id));
        }
    });

    connect(&voice_, &VoiceStore::camera_changed, this, [this] {
        update_controls();
        update_videos();
    });

    connect(&voice_, &VoiceStore::screen_changed, this, [this] {
        update_controls();
        update_tiles();
    });

    // Screens shared come and go with the tracks.
    connect(&voice_, &VoiceStore::video_tracks_changed, this, &CallView::update_tiles);
    connect(&voice_, &VoiceStore::watched_screens_changed, this, &CallView::update_tiles);
    connect(&avatars_, &AvatarStore::changed, this, &CallView::update_tiles);

    connect(feeds_, &VideoFeeds::frame_arrived, this, [this](const QString& member_id, core::VideoSource source) {
        bool screen = source == core::VideoSource::SCREEN;
        CallTile* tile = (screen ? screens_ : tiles_).value(member_id);
        bool watched = screen ? watched_screens_.contains(member_id) : watched_.contains(member_id);

        if (tile != nullptr && watched) {
            tile->video()->show_frame(feeds_->frame(member_id, source));
            tile->show_video(true);
        }
    });

    connect(&voice_.screen_capture(), &VideoCapture::frame_changed, this, [this] {
        QVideoFrame frame = voice_.screen_capture().frame();
        CallTile* tile = screens_.value(self_id());

        if (previewing_screen_ && tile != nullptr && frame.isValid()) {
            tile->video()->show_frame(frame);
            tile->show_video(true);
        }
    });

    // Taking the newest frame asks for the next one, so it is taken even when not shown.
    connect(&voice_.capture(), &CameraCapture::frame_changed, this, [this] {
        QVideoFrame frame = voice_.capture().frame();
        CallTile* tile = tiles_.value(self_id());

        if (previewing_ && tile != nullptr && frame.isValid()) {
            tile->video()->show_frame(frame);
            tile->show_video(true);
        }
    });

    update_controls();
}

CallView::~CallView()
{
    unwatch_all();
}

void CallView::show_channel(const QString& origin, const QString& channel_id)
{
    if (origin == origin_ && channel_id == channel_id_) {
        return;
    }

    unwatch_all();
    qDeleteAll(tiles_);
    tiles_.clear();
    order_.clear();
    qDeleteAll(screens_);
    screens_.clear();
    screen_order_.clear();
    keys_.clear();
    pinned_.clear();

    origin_ = origin;
    channel_id_ = channel_id;
    refresh();
}

void CallView::refresh()
{
    update_tiles();
    update_controls();
}

bool CallView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == grid_ && event->type() == QEvent::Resize) {
        layout_tiles();
    } else if (watched == filtered_window_ && event->type() == QEvent::WindowStateChange) {
        update_videos();
    }

    return QWidget::eventFilter(watched, event);
}

void CallView::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);

    // Minimizing the window leaves the view visible, but nobody sees it.
    if (filtered_window_ != window()) {
        if (filtered_window_ != nullptr) {
            filtered_window_->removeEventFilter(this);
        }

        filtered_window_ = window();
        filtered_window_->installEventFilter(this);
    }

    update_videos();
}

void CallView::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    update_videos();
}

bool CallView::here() const
{
    return !channel_id_.isEmpty() && voice_.in_channel(origin_, channel_id_);
}

QString CallView::self_id() const
{
    const GuildEntry* guild = store_.find(origin_);
    return guild != nullptr && guild->state ? QString::fromStdString(guild->state->self.id) : QString { };
}

bool CallView::on_screen() const
{
    return isVisible() && !window()->isMinimized();
}

void CallView::update_tiles()
{
    const GuildEntry* guild = store_.find(origin_);
    const core::GuildState* state = guild != nullptr && guild->state ? guild->state.get() : nullptr;
    QString self = self_id();
    bool joined = here();

    QStringList members;
    QHash<QString, const VoiceMemberState*> voices;

    if (joined && !self.isEmpty()) {
        members.push_back(self);
    }

    if (!channel_id_.isEmpty()) {
        for (const VoiceMemberState& voice : voice_.states(origin_)) {
            if (voice.channel_id != channel_id_) {
                continue;
            }

            voices.insert(voice.member_id, &voice);

            if (voice.member_id != self || !joined) {
                members.removeAll(voice.member_id);
                members.push_back(voice.member_id);
            }
        }
    }

    for (auto tile = tiles_.begin(); tile != tiles_.end();) {
        if (members.contains(tile.key())) {
            ++tile;
            continue;
        }

        if (watched_.remove(tile.key())) {
            bridge_.unwatch_video(view_, tile.key(), core::VideoSource::CAMERA);
            feeds_->release(tile.key(), core::VideoSource::CAMERA);
        }

        delete tile.value();
        tile = tiles_.erase(tile);
    }

    QHash<QString, std::pair<QString, QString>> looks;

    for (const QString& id : members) {
        CallTile*& tile = tiles_[id];

        if (tile == nullptr) {
            tile = new CallTile { grid_ };
            tile->clicked = [this, id] { clicked(id); };
            tile->show();
        }

        const core::Member* member = find_member(state, id.toStdString());
        QString name = member != nullptr ? member_name(*member) : id.left(8);
        QString avatar = member != nullptr && member->avatar ? avatars_.file(QString::fromStdString(member->issuer), QString::fromStdString(*member->avatar)) : QString { };

        const VoiceMemberState* voice = voices.value(id);
        bool muted = id == self && joined ? voice_.muted() || voice_.deafened()
                                          : voice != nullptr && (voice->self_mute || voice->self_deaf || voice->server_mute);

        tile->set_member(name, id, avatar, muted, voice_.speaking(id));
        looks.insert(id, { name, avatar });
    }

    QStringList screens;

    for (const QString& id : std::as_const(members)) {
        bool sharing = id == self ? voice_.screen() != core::LocalVideoState::OFF : voice_.video_track(id, core::VideoSource::SCREEN) != nullptr;

        if (joined && sharing) {
            screens.push_back(id);
        }
    }

    for (auto tile = screens_.begin(); tile != screens_.end();) {
        if (screens.contains(tile.key())) {
            ++tile;
            continue;
        }

        if (watched_screens_.remove(tile.key())) {
            bridge_.unwatch_video(view_, tile.key(), core::VideoSource::SCREEN);
            feeds_->release(tile.key(), core::VideoSource::SCREEN);
        }

        delete tile.value();
        tile = screens_.erase(tile);
    }

    for (const QString& id : std::as_const(screens)) {
        CallTile*& tile = screens_[id];

        if (tile == nullptr) {
            tile = new CallTile { grid_ };
            tile->clicked = [this, id] { clicked(SCREEN_KEY + id); };

            if (id != self) {
                auto* controls = new ScreenControls { voice_, id, tile };
                controls->show_buttons(true, true);
                tile->set_controls(controls);
                tile->watch_clicked = [this, id] { voice_.set_watching_screen(id, true); };

                connect(controls, &ScreenControls::pop_out_clicked, this, [this, id] {
                    ScreenWindow::show_screen(bridge_, voice_, id, screen_titles_.value(id), false, this);
                });

                connect(controls, &ScreenControls::full_screen_clicked, this, [this, id] {
                    ScreenWindow::show_screen(bridge_, voice_, id, screen_titles_.value(id), true, this);
                });

                connect(controls, &ScreenControls::stop_clicked, this, [this, id] { voice_.set_watching_screen(id, false); });
            }

            tile->show();
        }

        auto [name, avatar] = looks.value(id);
        screen_titles_.insert(id, tr("%1's screen").arg(name));
        tile->set_member(screen_titles_.value(id), id, avatar, false, false);

        if (id == self) {
            tile->set_screen(CallTile::Screen::NONE);
        } else if (!voice_.watching_screen(id)) {
            tile->set_screen(CallTile::Screen::OFFERED);
        } else {
            tile->set_screen(voice_.screen_in_window(id) ? CallTile::Screen::ELSEWHERE : CallTile::Screen::WATCHED);
        }
    }

    // Each screen sits beside its member's tile.
    QStringList keys;

    for (const QString& id : std::as_const(members)) {
        keys.push_back(id);

        if (screens.contains(id)) {
            keys.push_back(SCREEN_KEY + id);
        }
    }

    if (!keys.contains(pinned_)) {
        pinned_.clear();
    }

    bool reordered = keys != keys_;
    order_ = members;
    screen_order_ = screens;
    keys_ = keys;
    empty_->setVisible(order_.isEmpty());

    if (reordered) {
        layout_tiles();
    }

    update_videos();
}

void CallView::update_controls()
{
    bool joined = here();
    const core::Channel* channel = find_channel(store_.find(origin_), channel_id_);

    empty_name_->setText(channel != nullptr ? QString::fromStdString(channel->name) : QString { });
    join_button_->setVisible(!joined && channel != nullptr);
    mute_button_->setVisible(joined);
    camera_button_->setVisible(joined);
    screen_button_->setVisible(joined);
    leave_button_->setVisible(joined);

    bool muted = voice_.muted() || voice_.deafened();
    mute_button_->setChecked(muted);
    mute_button_->set_icon(muted ? QStringLiteral("mic-off") : QStringLiteral("mic"));
    mute_button_->setToolTip(muted ? tr("Unmute") : tr("Mute"));

    bool allowed = channel != nullptr && channel->permissions.video;
    bool camera = voice_.camera() != core::LocalVideoState::OFF;

    camera_button_->setEnabled(allowed || camera);
    camera_button_->setChecked(camera);
    camera_button_->set_icon(camera ? QStringLiteral("video") : QStringLiteral("video-off"));
    camera_button_->setToolTip(!allowed && !camera ? tr("You cannot use video in this channel") : camera ? tr("Turn Off Camera") : tr("Turn On Camera"));

    bool may_share = channel != nullptr && channel->permissions.stream;
    bool sharing = voice_.screen() != core::LocalVideoState::OFF;

    screen_button_->setEnabled(may_share || sharing);
    screen_button_->setChecked(sharing);
    screen_button_->setToolTip(!may_share && !sharing ? tr("You cannot share your screen in this channel") : sharing ? tr("Stop Sharing") : tr("Share Your Screen"));
}

void CallView::update_videos()
{
    bool active = on_screen() && here();
    QString self = self_id();
    QHash<QString, core::VideoQuality> wanted;
    QSet<QString> wanted_screens;

    // Screens first: the user chose to watch them. Those in a window of their own are watched there.
    if (active) {
        for (const QString& id : std::as_const(screen_order_)) {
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

        if (CallTile* tile = screens_.value(*watch)) {
            tile->show_video(false);
        }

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
        for (const QString& id : std::as_const(order_)) {
            const VideoTrackInfo* track = voice_.video_track(id, core::VideoSource::CAMERA);

            if (id != self && track != nullptr && !track->muted && std::cmp_less(wanted.size() + wanted_screens.size(), core::MAX_WATCHED_VIDEOS)) {
                wanted.insert(id, quality_for(*tiles_.value(id)));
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

        if (CallTile* tile = tiles_.value(watch.key())) {
            tile->show_video(false);
        }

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

    previewing_screen_ = active && voice_.screen() != core::LocalVideoState::OFF;

    if (CallTile* own_screen = screens_.value(self)) {
        if (!previewing_screen_) {
            own_screen->show_video(false);
        } else if (!own_screen->video()->isVisibleTo(own_screen)) {
            QVideoFrame frame = voice_.screen_capture().frame();

            if (frame.isValid()) {
                own_screen->video()->show_frame(frame);
                own_screen->show_video(true);
            }
        }
    }

    previewing_ = active && voice_.camera() != core::LocalVideoState::OFF;
    CallTile* own = tiles_.value(self);

    if (own == nullptr) {
        return;
    }

    own->video()->set_mirrored(true);

    if (!previewing_) {
        own->show_video(false);
        return;
    }

    // A tile that is new, or was hidden, shows the newest frame without waiting for the next.
    if (!own->video()->isVisibleTo(own)) {
        QVideoFrame frame = voice_.capture().frame();

        if (frame.isValid()) {
            own->video()->show_frame(frame);
            own->show_video(true);
        }
    }
}

void CallView::layout_tiles()
{
    QRect area = grid_->rect().adjusted(GRID_MARGIN, GRID_MARGIN, -GRID_MARGIN, -GRID_MARGIN);
    empty_->setGeometry(area);

    if (pinned_.isEmpty() || keys_.size() < 2) {
        place(area, keys_);
    } else {
        // The pinned tile takes the room; the others sit in a strip below.
        QStringList others = keys_;
        others.removeOne(pinned_);

        int strip = std::clamp(area.height() / 4, 90, 220);
        place(area.adjusted(0, 0, 0, -(strip + TILE_GAP)), { pinned_ });
        place(QRect { area.left(), area.bottom() + 1 - strip, area.width(), strip }, others);
    }

    update_videos();
}

void CallView::clicked(const QString& key)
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
    layout_tiles();
}

CallTile* CallView::tile_for(const QString& key) const
{
    return key.startsWith(SCREEN_KEY) ? screens_.value(key.mid(SCREEN_KEY.size())) : tiles_.value(key);
}

void CallView::place(const QRect& area, const QStringList& keys)
{
    auto count = static_cast<int>(keys.size());

    if (count == 0 || area.isEmpty()) {
        return;
    }

    // The column count that makes the 16:9 tiles largest.
    int columns = 1;
    double width = 0;

    for (int candidate = 1; candidate <= count; ++candidate) {
        int rows = (count + candidate - 1) / candidate;
        double by_width = static_cast<double>(area.width() - (candidate - 1) * TILE_GAP) / candidate;
        double by_height = static_cast<double>(area.height() - (rows - 1) * TILE_GAP) / rows * 16 / 9;
        double fitted = std::min(by_width, by_height);

        if (fitted > width) {
            width = fitted;
            columns = candidate;
        }
    }

    int tile_width = static_cast<int>(std::floor(width));
    int tile_height = tile_width * 9 / 16;
    int rows = (count + columns - 1) / columns;
    int top = area.top() + (area.height() - (rows * tile_height + (rows - 1) * TILE_GAP)) / 2;

    for (int index = 0; index < count; ++index) {
        int row = index / columns;
        int column = index % columns;
        int in_row = std::min(columns, count - row * columns);
        int left = area.left() + (area.width() - (in_row * tile_width + (in_row - 1) * TILE_GAP)) / 2;

        tile_for(keys[index])->setGeometry(left + column * (tile_width + TILE_GAP), top + row * (tile_height + TILE_GAP), tile_width, tile_height);
    }
}

void CallView::unwatch_all()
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
