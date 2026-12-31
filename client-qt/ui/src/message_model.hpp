// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "markdown.hpp"

#include <QAbstractListModel>
#include <QColor>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QPixmap>
#include <QRectF>
#include <QRegularExpression>
#include <QSize>
#include <QString>
#include <QVariant>

#include <memory>
#include <optional>
#include <vector>

class QQuickPaintedItem;

namespace binguschat::ui {

class AttachmentPreviews;
class AvatarStore;
class LinkedImages;

struct AttachmentRow {
    QString id;
    QString filename;
    qint64 size = 0;

    // Set for pictures the client can show: their size in pixels, and for unsent ones the file itself (a
    // video's thumbnail).
    QSize image;
    QString local_file;

    // For an image the text links to instead of an attached file: its URL, and whether it waits for a
    // click to load.
    QString link;
    bool blocked = false;

    // Of the content, for a file the guild knows it for.
    QString hash = { };

    // Of a video's thumbnail, when it has one.
    QString thumbnail_hash = { };

    // The size a video is shown at; invalid for anything else.
    QSize video = { };

    bool operator==(const AttachmentRow&) const = default;
};

// The preview of a link: a card with what its page says, and its picture.
struct EmbedRow {
    QString url;
    QString site;
    QString title;
    QString description;

    // Empty without a picture. The size is in pixels, invalid until known; the file is empty until it is
    // on this device, and `blocked` when it waits for a click to load.
    QString image;
    QSize size;
    QString file;
    bool blocked = false;

    // The video the picture stands for: its URL, or empty.
    QString video;

    QDateTime at;

    bool operator==(const EmbedRow&) const = default;
};

// Without text, the message was deleted or is not known; `notice` says which.
struct ReplyLine {
    QString id;
    QString cursor;
    QString author;
    QColor author_color;
    QString text;
    QString notice;

    bool operator==(const ReplyLine&) const = default;
};

// A reaction with a custom emoji of the guild is "custom:" and the emoji's ID.
inline constexpr QLatin1StringView CUSTOM_REACTION_PREFIX { "custom:" };

struct ReactionChip {
    QString emoji;
    int count = 0;
    bool me = false;

    // Custom emoji: the name between colons (a placeholder once the guild has deleted it), and the
    // hash of its image, empty when it is gone.
    QString name;
    QString hash;

    bool operator==(const ReactionChip&) const = default;
};

// One row of the message view: a message, an unsent message, or a marker at either end.
struct MessageRow {
    enum class Kind {
        // The beginning of the channel: nothing older exists.
        START,
        // Older history exists; it loads when this row scrolls into view.
        OLDER,
        // Newer history exists, at the bottom in place of unsent messages; likewise.
        NEWER,
        MESSAGE,
        PENDING,
        // A pin entry: the author pinned the message in `reply`.
        PIN,
    };

    Kind kind = Kind::MESSAGE;

    // Stable across snapshots: "m:" and the message ID, "p:" and the client message ID.
    QString key;

    // Message ID, or client message ID for unsent ones.
    QString id;
    QString author_id;
    QString author;
    QColor author_color;

    // The author's avatar: its URL and the ID server it is on (empty without one).
    QString author_issuer;
    QString author_avatar;
    QDateTime at;
    QDateTime edited_at;

    // The content as people read it, mentions written as names. For START, the channel's name; for OLDER, empty.
    QString text;

    // The content formatted, shared by the snapshots that keep the message as it is. Null without content.
    std::shared_ptr<const markdown::Document> document;

    bool edited = false;
    QList<AttachmentRow> attachments;
    QList<EmbedRow> embeds;

    // Replies: the message answered. A reply always starts a group.
    std::optional<ReplyLine> reply;

    // In the order each emoji was first added.
    QList<ReactionChip> reactions;

    bool deleted = false;
    bool mentions_me = false;
    bool own = false;
    bool pinned = false;

    // Unsent messages: failed ones say why.
    bool failed = false;
    QString failure;

    // A new author, a long pause or a new day starts a group: name and avatar are shown again.
    bool group_start = true;
    bool day_start = false;

    // Messages found away from their channel: the channel, named with the day where either changes.
    QString place;

    // Raised by the model whenever anything above changes; the view caches heights by it.
    quint64 version = 0;

    // Compares what is shown, not the version.
    [[nodiscard]] bool same_as(const MessageRow& other) const;

    [[nodiscard]] bool has_text() const noexcept { return edited || (document && !document->empty()); }
};

// A member's name as shown: display name, else username, else the identity's subject.
[[nodiscard]] QString member_name(const core::Member& member);

// The guild's member with this ID (the signed-in one included), or null.
[[nodiscard]] const core::Member* find_member(const core::GuildState* state, const std::string& id);

// The color of the member's highest colored role; invalid when none has one.
[[nodiscard]] QColor role_color(const core::GuildState* state, const core::Member* member);

// A message's content as people read it: formatting removed, mentions (<@member-id>) as @Name.
[[nodiscard]] QString readable_text(const core::GuildState* state, const QString& content);

// The open channel's rows, oldest first. Each snapshot from the core replaces the rows, but rows
// that stay keep their place: only the changed range is removed and inserted, so the view keeps its
// selection and scroll position.
class MessageModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        KEY = Qt::UserRole + 1,
        KIND,
        KIND_NAME,
        AUTHOR,
        AUTHOR_COLOR,
        AVATAR,
        TIME,
        DATE,
        GROUP_START,
        DAY_START,
        DELETED,
        FAILED,
        STATUS,
        MENTIONS_ME,
        HAS_TEXT,
        VERSION,
        REPLY,
        ATTACHMENTS,
        STARS,
        EMBEDS,
        REACTIONS,
        PIECES,
    };

    explicit MessageModel(QObject* parent = nullptr);

    // Where avatars and previews come from; rows show them as they arrive.
    void set_avatars(AvatarStore* avatars);
    void set_previews(AttachmentPreviews* previews);

    // Shows the images that messages link to. Call update_links() when they change.
    // What names a video to the player, or empty.
    [[nodiscard]] static QString video_item(const AttachmentRow& attachment);
    [[nodiscard]] static QString video_item(const MessageRow& row, const EmbedRow& embed);

    void set_links(LinkedImages* links);
    [[nodiscard]] LinkedImages* links() const noexcept { return links_; }
    void update_links();

    // Saves a GIF of a message for the picker, or removes it.
    void toggle_saved_gif(const MessageRow& row, int attachment);

    // The picture of one of the guild's custom emoji; null until it is on this device. For an animated
    // one, the frame showing now for the `viewer` painting it in `area`.
    [[nodiscard]] QPixmap custom_emoji_image(const QString& id, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area) const;

    // The user's own picture is the account's, which is newer than what guilds were last told.
    void set_self_avatar(const QString& file);

    // The guild's state, for names, colors and who "me" is. Rows are rebuilt with it.
    void set_guild(const GuildStatePtr& state);

    void set_messages(const ChannelMessagesPtr& messages);

    // Messages found away from their channel (search results, pins) in place of a channel's: each
    // stands alone, and with `more` a last row stands for the next page.
    void set_found(const QList<FoundMessage>& messages, bool more, const QRegularExpression& highlight = { });

    void clear();

    [[nodiscard]] const ChannelMessagesPtr& messages() const noexcept;
    [[nodiscard]] const GuildStatePtr& guild() const noexcept;
    [[nodiscard]] const MessageRow& row(int index) const;
    [[nodiscard]] int find(const QString& key) const;

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

private:
    // A message's text as parsed, which stays right while its revision and the guild state do.
    struct Parsed {
        int revision = 0;
        const core::GuildState* state = nullptr;
        std::shared_ptr<const markdown::Document> document;
        QString text;

        // For found messages, which have no revision: the content parsed.
        QString source;
    };

    void rebuild();
    [[nodiscard]] std::vector<MessageRow> build();
    [[nodiscard]] std::vector<MessageRow> build_found();
    void add_linked_images(MessageRow& row) const;
    [[nodiscard]] EmbedRow embed_row(const core::Embed& embed) const;
    void refresh(Role role);
    [[nodiscard]] QString avatar_of(const MessageRow& row) const;
    [[nodiscard]] QVariantList attachments_of(const MessageRow& row) const;
    [[nodiscard]] QVariantList embeds_of(const MessageRow& row) const;

    // For each attachment, "saved" or "unsaved" when it is a GIF the user can save, else empty. Apart
    // from the attachments, so that saving one does not load them again.
    [[nodiscard]] QStringList stars_of(const MessageRow& row) const;
    [[nodiscard]] QString file_of(const AttachmentRow& attachment) const;
    [[nodiscard]] bool animated(const QString& file) const;
    [[nodiscard]] QVariantList reactions_of(const MessageRow& row) const;

    GuildStatePtr guild_;
    ChannelMessagesPtr messages_;
    std::optional<QList<FoundMessage>> found_;
    bool found_more_ = false;
    QRegularExpression highlight_;
    std::vector<MessageRow> rows_;
    quint64 next_version_ = 1;

    // By message ID, for the messages of the last build only.
    QHash<QString, Parsed> parsed_;

    AvatarStore* avatars_ = nullptr;
    AttachmentPreviews* previews_ = nullptr;
    LinkedImages* links_ = nullptr;
    QString self_avatar_;
    mutable QHash<QString, bool> animated_;
};

} // namespace binguschat::ui
