// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "image_viewer.hpp"
#include "quick.hpp"

#include <QObject>
#include <QPoint>
#include <QRegularExpression>
#include <QtQmlIntegration>

namespace binguschat::ui {

class AttachmentPreviews;
class AvatarStore;
class LinkedImages;
class VideoPlayer;
struct VideoSource;
class MessageList;
class MessageModel;
struct MessageRow;

// Stays at the bottom while the user is there, keeps the first visible message in place when
// history loads above, and asks for more history when either end comes into view.
class MessageView : public QObject {
    Q_OBJECT
    Q_MOC_INCLUDE("message_list.hpp")
    QML_ELEMENT
    QML_UNCREATABLE("Made by the views that show messages")

    Q_PROPERTY(binguschat::ui::MessageList* list READ list CONSTANT)

public:
    // With `browsing`, messages found away from their channel; see MessageList::browsing.
    explicit MessageView(ToScreen to_screen, bool browsing = false, QObject* parent = nullptr);

    [[nodiscard]] MessageList* list() const noexcept { return list_; }

    [[nodiscard]] MessageModel* messages() const noexcept;

    // Another channel: forget the old rows and start at the bottom.
    void clear_messages();

    void set_guild(const GuildStatePtr& state);

    // With `reveal`, the view scrolls to that message, when it is there, instead of keeping its place.
    void set_messages(const ChannelMessagesPtr& messages, const QString& reveal = { });

    void set_found(const QList<FoundMessage>& messages, bool more, const QRegularExpression& highlight = { });

    // Scrolls to a loaded message and highlights it for a moment.
    void reveal(const QString& key);

    // Marks a loaded message as the one being acted on, and scrolls it into view.
    void select(const QString& key);

    void set_self_avatar(const QString& file);
    void set_avatars(AvatarStore* avatars);
    void set_previews(AttachmentPreviews* previews);
    void set_links(LinkedImages* links);
    void set_video(VideoPlayer* video);

    void scroll_to_bottom();

    // A line over the messages about loading them; `failed` when something went wrong.
    void set_status(const QString& status, bool failed = false);
    [[nodiscard]] QString status() const;

    // A message's text and the names of its attachments.
    [[nodiscard]] static QString plain_text(const MessageRow& row);

    // The selected text, from the first message to the last: one message's part alone, or
    // "[time] Author: text" lines.
    [[nodiscard]] QString selected_text() const;

    [[nodiscard]] bool has_text_selection() const noexcept;
    void clear_text_selection();

signals:
    void older_requested();
    void newer_requested();

    // The bottom was reached while newer history is missing: show the latest messages instead.
    void latest_requested();
    void attachment_clicked(const QString& attachment_id, const QString& hash, const QString& filename);
    void picture_clicked(const ViewedPicture& picture);
    void video_clicked(const VideoSource& video);

    // The avatar or name of a message's author was clicked, at `global`. Sent once the click is
    // known not to be the start of a double click.
    void author_clicked(const QString& member_id, QPoint global);

    // ... or double-clicked.
    void author_opened(const QString& member_id);

    // The line above a reply was clicked: show the message it answers. Also a pin entry's link to
    // the pinned message.
    void reply_clicked(const QString& message_id, const QString& cursor);

    // A pin entry's link to the channel's pins was clicked.
    void pins_requested();

    // A reaction chip was clicked: add the user's reaction with `emoji`, or remove it.
    void reaction_clicked(const QString& message_id, const QString& emoji, bool add);

    // The button after a message's reactions was clicked, at `point` in the scene: choose another emoji.
    void add_reaction_clicked(const QString& message_id, QPointF point);

    // A message was right-clicked at `global`, over `link` when there is one.
    void menu_requested(const QString& key, const QString& link, QPoint global);

    // While browsing, a message was clicked.
    void message_chosen(const QString& message_id);

private:
    void open_link(const QString& url, bool masked);

    MessageList* list_;
    ToScreen to_screen_;
    AttachmentPreviews* previews_ = nullptr;
};

} // namespace binguschat::ui
