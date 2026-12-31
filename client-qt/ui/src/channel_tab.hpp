// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "quick.hpp"

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QUrl>
#include <QtQmlIntegration>

class QTimer;
class QWindow;

namespace binguschat::ui {

class AttachmentPreviews;
class LinkedImages;
class VideoPlayer;
class AvatarStore;
class CallScene;
class ComposeBox;
class Composer;
class EmojiPicker;
class GuildStore;
class PictureView;
class MessageView;
class VoiceStore;
struct ViewedPicture;

// Numbers the views the tabs open on channels: each tab's view has its own window of history.
class OpenChannels {
public:
    [[nodiscard]] quint64 next_view() noexcept { return ++last_; }

private:
    quint64 last_ = 0;
};

// Drafts by channel, shared by the tabs. Attached files are kept in memory only.
class DraftStore : public QObject {
    Q_OBJECT

public:
    explicit DraftStore(Bridge& bridge, QObject* parent = nullptr);

    [[nodiscard]] QString text(const QString& origin, const QString& channel_id) const;
    [[nodiscard]] QStringList files(const QString& origin, const QString& channel_id) const;
    void save(const QString& origin, const QString& channel_id, const QString& text, const QStringList& files);

signals:
    void restored(const QString& origin, const QString& channel_id, const QString& text);
    void cleared();

private:
    Bridge& bridge_;
    QHash<QString, QString> texts_;
    QHash<QString, QStringList> files_;
};

// What a tab shows in place of messages: why there are none, and what fixes it. Drawn by
// ChannelNotice.qml.
class TabNotice : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ChannelTab")

    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(QString action_text READ action_text NOTIFY changed)

public:
    using QObject::QObject;

    [[nodiscard]] const QString& text() const noexcept { return text_; }
    [[nodiscard]] const QString& action_text() const noexcept { return action_text_; }

    // Without an action, no button.
    void set(const QString& text, const QString& action_text = { });

    Q_INVOKABLE void act();

signals:
    void changed();
    void acted();

private:
    QString text_;
    QString action_text_;
};

// One tab: a channel's messages and its composer, or a voice channel's call. Drawn by ChannelPane.qml.
class ChannelTab : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ClientPage")
    Q_MOC_INCLUDE("call_scene.hpp")
    Q_MOC_INCLUDE("image_viewer.hpp")
    Q_MOC_INCLUDE("compose_box.hpp")
    Q_MOC_INCLUDE("message_view.hpp")

    Q_PROPERTY(binguschat::ui::TabNotice* notice READ notice CONSTANT)
    Q_PROPERTY(binguschat::ui::MessageView* messages READ messages CONSTANT)
    Q_PROPERTY(binguschat::ui::ComposeBox* box READ box CONSTANT)
    Q_PROPERTY(binguschat::ui::CallScene* scene READ scene CONSTANT)

    // "notice", "messages" or "call".
    Q_PROPERTY(QString page READ page NOTIFY page_changed)
    Q_PROPERTY(bool composing READ composing NOTIFY page_changed)

    // The picture shown over the window, or null.
    Q_PROPERTY(binguschat::ui::PictureView* picture READ picture NOTIFY picture_changed)

public:
    // `host` is the window the tab is shown in, for the windows it opens.
    ChannelTab(Bridge& bridge, GuildStore& store, VoiceStore& voice, OpenChannels& channels, DraftStore& drafts, AvatarStore& avatars,
        LinkedImages& links, VideoPlayer& video, EmojiPicker& emoji, QWindow& host, ToScreen to_screen, QObject* parent = nullptr);
    ~ChannelTab() override;

    ChannelTab(const ChannelTab&) = delete;
    ChannelTab& operator=(const ChannelTab&) = delete;
    ChannelTab(ChannelTab&&) = delete;
    ChannelTab& operator=(ChannelTab&&) = delete;

    [[nodiscard]] QString origin() const;
    [[nodiscard]] QString channel_id() const;

    // An empty channel ID shows the guild without a channel. The channel left goes into the history.
    void show_channel(const QString& origin, const QString& channel_id);

    // Shows the channel scrolled to one of its messages, loading the history around it when it is not
    // in what is loaded.
    void show_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor);

    [[nodiscard]] bool can_go_back() const;
    [[nodiscard]] bool can_go_forward() const;
    void go_back();
    void go_forward();
    void clear_history();

    // "#general", or "New Tab".
    [[nodiscard]] QString title() const;

    // "#general — Guild", the guild alone, or empty.
    [[nodiscard]] QString full_title() const;

    void guild_changed(const QString& origin);
    void set_self_avatar(const QString& file);

    [[nodiscard]] MessageView* messages() const noexcept;
    [[nodiscard]] Composer* composer() const noexcept;
    [[nodiscard]] TabNotice* notice() const noexcept { return notice_; }
    [[nodiscard]] ComposeBox* box() const;
    [[nodiscard]] PictureView* picture() const;
    [[nodiscard]] CallScene* scene() const noexcept { return scene_; }
    [[nodiscard]] const QString& page() const noexcept { return page_; }
    [[nodiscard]] bool composing() const noexcept { return composing_; }

    // Files dragged over the tab, which go with the next message: whether they are taken.
    Q_INVOKABLE bool drag_entered(const QList<QUrl>& urls);
    Q_INVOKABLE void drag_left();
    Q_INVOKABLE void dropped(const QList<QUrl>& urls);
    [[nodiscard]] QString notice_text() const;
    [[nodiscard]] QString message_status() const;

signals:
    void title_changed();
    void join_requested();
    void status_message(const QString& message);
    void history_changed();

    void author_clicked(const QString& origin, const QString& member_id, QPoint global);

    void author_opened(const QString& origin, const QString& member_id);

    void pins_requested();

    void page_changed();
    void picture_changed();

private:
    struct Place {
        QString origin;
        QString channel_id;
    };

    void go_to(const QString& origin, const QString& channel_id);
    [[nodiscard]] bool showing_call() const;
    void step(QList<Place>& from, QList<Place>& to);

    void set_page(const QString& page);
    void update_notice();
    void update_composer();
    void open_channel();
    void close_channel();
    void request_older();
    void request_newer();
    void request_latest();
    void messages_changed(const ChannelMessagesPtr& messages);
    void messages_failed(quint64 request, quint64 view, const QString& origin, const QString& channel_id, const QString& message);
    void set_message_status(const QString& text, bool failed = false);
    void show_message_menu(const QString& key, const QString& link, QPoint global);
    void save_attachment(const QString& attachment_id, const QString& hash, const QString& filename);
    void save_file(const QString& file, const QString& filename);
    void view_picture(const ViewedPicture& picture);

    void save_draft();
    void load_draft();
    void send(const QString& content, const QStringList& files, const QString& reply_to);
    void edit(const QString& message_id, const QString& content, int revision);
    void start_edit(const QString& message_id);
    void reply_to(const QString& message_id);
    void react(const QString& message_id, const QString& emoji, bool add);
    void pin(const QString& message_id, bool pin);

    // Lets the user choose an emoji to react to the message with, the picker's corner at `global`.
    void choose_reaction(const QString& message_id, QPointF point);
    [[nodiscard]] static QString reaction_key(const QString& picked);
    void edit_last();
    void update_typing();

    Bridge& bridge_;
    GuildStore& store_;
    DraftStore& drafts_;

    QString origin_;
    QString channel_id_;
    GuildStatePtr composer_state_;
    QString composer_channel_;
    QList<Place> back_;
    QList<Place> forward_;

    // What the core has open for this tab, which lags show_channel until the channel exists.
    QString open_origin_;
    QString open_channel_;

    // The view the core keeps for this tab, whatever channel it shows.
    quint64 view_ = 0;
    quint64 older_request_ = 0;
    QString older_first_;
    quint64 newer_request_ = 0;
    QString newer_last_;
    quint64 latest_request_ = 0;
    quint64 around_request_ = 0;

    // The message to scroll to once it is loaded, by row key.
    QString reveal_;
    QString open_failure_;

    QWindow& host_;
    ToScreen to_screen_;
    QString page_;
    bool composing_ = false;

    // Why the open guild refused our protocol version; empty otherwise.
    QString outdated_;
    TabNotice* notice_ = nullptr;
    MessageView* message_view_ = nullptr;
    CallScene* scene_ = nullptr;
    AttachmentPreviews* previews_ = nullptr;
    QPointer<PictureView> picture_;
    Composer* composer_ = nullptr;
    QTimer* draft_timer_ = nullptr;
    EmojiPicker& emoji_;
    AvatarStore* avatars_ = nullptr;

    // Who is typing where, for every channel heard of, so switching channels shows it at once.
    QHash<QPair<QString, QString>, QStringList> typists_;

    QHash<quint64, QString> downloads_;
    QSet<quint64> sends_;
    QSet<quint64> edits_;
    QSet<quint64> deletes_;
    QSet<quint64> reactions_;
    QHash<quint64, bool> pins_;
};

} // namespace binguschat::ui
