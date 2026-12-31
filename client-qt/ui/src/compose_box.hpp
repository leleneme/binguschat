// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"

#include <QColor>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QQuickTextDocument>
#include <QRectF>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QtQmlIntegration>

#include <optional>
#include <vector>

class QImage;
class QMimeData;
class QPixmap;
class QQuickPaintedItem;
class QTextCursor;

namespace binguschat::ui {

class AvatarStore;
class CustomEmojiObject;

namespace emoji {
    struct Emoji;
}

class VideoThumbnails;

// What the composer shows and does, for its QML: the text (in the QML's own text document), the files
// to send, editing and replying, and suggestions. Mentions are written as @Name and sent as
// <@member-id>. A custom emoji is one character of the document, drawn as its picture, and sent as
// <:name:id>.
class ComposeBox : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by Composer")

    Q_PROPERTY(QQuickTextDocument* document READ document WRITE set_document NOTIFY document_changed)

    // The box's place in the view, and its height with one line; the QML sets them.
    Q_PROPERTY(QRectF field_rect READ field_rect WRITE set_field_rect NOTIFY field_changed)
    Q_PROPERTY(int field_height READ field_height WRITE set_field_height NOTIFY field_changed)

    Q_PROPERTY(bool can_send READ can_send NOTIFY changed)
    Q_PROPERTY(QString blocked_text READ blocked_text NOTIFY changed)
    Q_PROPERTY(QString placeholder READ placeholder NOTIFY changed)
    Q_PROPERTY(bool editing READ editing NOTIFY changed)
    Q_PROPERTY(bool replying READ replying NOTIFY changed)
    Q_PROPERTY(QString reply_author READ reply_author NOTIFY changed)
    Q_PROPERTY(QColor reply_color READ reply_color NOTIFY changed)

    // Each file to send: path, name, url, tip, picture, animated.
    Q_PROPERTY(QVariantList files READ file_list NOTIFY files_changed)
    Q_PROPERTY(bool can_attach READ can_attach NOTIFY changed)
    Q_PROPERTY(int max_files READ max_files CONSTANT)

    // Characters left before the guild's limit, shown only near it.
    Q_PROPERTY(int remaining READ remaining NOTIFY changed)
    Q_PROPERTY(bool counter_shown READ counter_shown NOTIFY changed)
    Q_PROPERTY(QString counter_tip READ counter_tip NOTIFY changed)

    Q_PROPERTY(bool dropping READ dropping NOTIFY changed)
    Q_PROPERTY(QString drop_text READ drop_text NOTIFY changed)
    Q_PROPERTY(int bottom_margin READ bottom_margin NOTIFY changed)

    // Who else is typing in the channel, as styled text, or empty.
    Q_PROPERTY(QString typing READ typing NOTIFY typing_changed)

    // Suggestions: members (name, detail, avatar) or emoji (name, detail, picture), under a caption.
    Q_PROPERTY(bool completing READ completing NOTIFY completions_changed)
    Q_PROPERTY(QString completion_caption READ completion_caption NOTIFY completions_changed)
    Q_PROPERTY(QVariantList completions READ completion_list NOTIFY completions_changed)
    Q_PROPERTY(int completion_current READ completion_current NOTIFY completions_changed)

public:
    // The guild's limit on a message's length, in code points; and on files per message.
    static constexpr int MAX_LENGTH = 4000;
    static constexpr int MAX_FILES = 10;
    static constexpr int MAX_SUGGESTIONS = 10;

    explicit ComposeBox(QObject* parent = nullptr);

    [[nodiscard]] QQuickTextDocument* document() const;
    void set_document(QQuickTextDocument* document);
    [[nodiscard]] QRectF field_rect() const noexcept { return field_rect_; }
    void set_field_rect(const QRectF& rect);
    [[nodiscard]] int field_height() const noexcept { return field_height_; }
    void set_field_height(int height);

    [[nodiscard]] bool can_send() const noexcept { return can_send_; }
    [[nodiscard]] QString blocked_text() const { return blocked_text_; }
    [[nodiscard]] QString placeholder() const { return placeholder_; }
    [[nodiscard]] bool editing() const noexcept;
    [[nodiscard]] bool replying() const noexcept;
    [[nodiscard]] QString reply_author() const { return reply_author_; }
    [[nodiscard]] QColor reply_color() const { return reply_color_; }
    [[nodiscard]] QVariantList file_list() const;
    [[nodiscard]] bool can_attach() const noexcept;
    [[nodiscard]] static int max_files() noexcept { return MAX_FILES; }
    [[nodiscard]] int remaining() const;
    [[nodiscard]] bool counter_shown() const;
    [[nodiscard]] QString counter_tip() const;
    [[nodiscard]] bool dropping() const noexcept { return dropping_; }
    [[nodiscard]] QString drop_text() const;
    [[nodiscard]] int bottom_margin() const noexcept { return bottom_margin_; }
    [[nodiscard]] const QString& typing() const noexcept { return typing_; }
    [[nodiscard]] bool completing() const noexcept;
    [[nodiscard]] QString completion_caption() const { return caption_; }
    [[nodiscard]] QVariantList completion_list() const;
    [[nodiscard]] int completion_current() const noexcept { return current_; }

    void set_channel(const GuildStatePtr& state, const QString& channel_id);
    void set_avatars(AvatarStore* avatars);
    void set_self_avatar(const QString& file);
    void set_paste_directory(const QString& directory);
    void set_thumbnails(VideoThumbnails& thumbnails);
    void set_dropping(bool dropping);
    void set_bottom_margin(int margin);
    void set_typing(const QString& typing);

    // The text in the box, as typed; a custom emoji is :name:.
    [[nodiscard]] QString text() const;

    // Replaces the text as the user would: a draft to save. Custom emoji of the guild are written
    // <:name:id>.
    void set_text(const QString& text);

    // The text as it would be sent (mentions as <@member-id>). While editing, the draft put aside.
    [[nodiscard]] QString draft() const;
    void set_draft(const QString& content);

    [[nodiscard]] QStringList files() const;
    void add_files(const QStringList& paths);
    void clear_files();

    // Sends a message of its own, with the reply under way; the text and files in the box stay.
    void send_alone(const QString& content, const QStringList& files = { });

    void start_edit(const QString& message_id, const QString& content, int revision);
    [[nodiscard]] QString editing_id() const;
    void start_reply(const QString& message_id, const QString& author, const QColor& author_color);
    [[nodiscard]] QString reply_id() const;

    [[nodiscard]] QString to_wire(const QString& text) const;
    [[nodiscard]] QString from_wire(const QString& content);

    // The picture of a custom emoji (its ID) `size` pixels wide at a device pixel ratio; null while it
    // is not on this device. An animated one is for the item showing it, in the `area` of it.
    [[nodiscard]] QPixmap custom_image(const QString& id, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area) const;

    // Local files in a drag or paste, or none when it holds anything else.
    [[nodiscard]] static QStringList local_files(const QMimeData* data);
    [[nodiscard]] static QStringList local_files(const QList<QUrl>& urls);

    // A key typed in the box; true when it was handled here.
    Q_INVOKABLE bool key(int key, int modifiers);

    // Pastes the clipboard: files and pictures become attachments. False for text, which the box pastes.
    Q_INVOKABLE bool paste();

    Q_INVOKABLE void set_cursor(int position, int selection_start, int selection_end);

    // Inserts at the cursor; <:name:id> of an emoji the guild has becomes the emoji.
    Q_INVOKABLE void insert(const QString& text);

    // Copies or cuts the selection as text when it holds a custom emoji, so it goes out as :name:.
    // False when it holds none: the field does it.
    Q_INVOKABLE bool copy(bool cut);
    Q_INVOKABLE void remove_file(const QString& path);
    Q_INVOKABLE void view_file(const QString& path);
    Q_INVOKABLE void pick_completion(int index);
    Q_INVOKABLE void point_completion(int index);
    Q_INVOKABLE void hide_completions();
    Q_INVOKABLE void cancel_edit();
    Q_INVOKABLE void cancel_reply();
    Q_INVOKABLE void request_attach();
    // `corner` is the field's top right, in the scene.
    Q_INVOKABLE void request_emoji(QPointF corner);
    Q_INVOKABLE void request_gifs(QPointF corner);

    // Tab, while suggestions show, picks the one highlighted; true when it did.
    Q_INVOKABLE bool tab();

signals:
    void document_changed();
    void field_changed();
    void changed();
    void typing_changed();
    void completions_changed();
    void files_changed();
    void custom_images_changed();

    void cursor_requested(int position);
    void focus_requested();

    void attach_requested();
    void emoji_requested(QPointF corner);
    void gifs_requested(QPointF corner);
    void file_view_requested(const QString& path);

    void send_requested(const QString& content, const QStringList& files, const QString& reply_to);
    void edit_requested(const QString& message_id, const QString& content, int revision);
    void edit_last_requested();
    void draft_changed();
    void notice(const QString& message);

private:
    struct Suggestion {
        QString id;
        QString name;
        QString username;
        QString issuer;
        QString avatar;
        bool self = false;
    };

    struct Completion {
        QString value;
        QString label;
        QString detail;
        QString key;
        QString issuer;
        QString avatar;
        bool self = false;
        const emoji::Emoji* emoji = nullptr;

        // A custom emoji of the guild: its image's hash (`value` is its name and `key` its ID).
        QString custom_hash;
        bool custom_animated = false;
    };

    [[nodiscard]] QTextDocument* text_document() const;
    [[nodiscard]] QTextCursor cursor() const;
    void apply(const QTextCursor& cursor);
    void load(const QString& text);

    // The document's text, a custom emoji as the one character that stands for it; and with each as
    // <:name:id>.
    [[nodiscard]] QString plain() const;
    [[nodiscard]] QString wire_text() const;
    [[nodiscard]] QString flatten(const QString& piece, qsizetype offset, bool wire) const;
    void insert_emoji(QTextCursor& cursor, const QString& id) const;
    void insert_text(QTextCursor& cursor, const QString& text, bool shortcodes) const;
    void attach_image(const QImage& image);
    void submit();
    void text_changed();
    void update_completion();
    [[nodiscard]] bool update_mention_completion();
    void update_shortcode_completion();
    void show_completions(const QString& caption, std::vector<Completion> entries, bool mention);
    void complete(const QString& name, const QString& id);
    void complete_shortcode(const QString& name);
    void complete_custom(const QString& name);
    void convert_shortcode();
    void rebuild_files();
    [[nodiscard]] QString emoji_to_wire(const QString& text) const;
    [[nodiscard]] QString mentions_to_wire(const QString& text) const;

    QPointer<QQuickTextDocument> document_;
    CustomEmojiObject* emoji_object_;
    QRectF field_rect_;
    int field_height_ = 0;

    AvatarStore* avatars_ = nullptr;
    QString self_avatar_;
    QString paste_directory_;
    VideoThumbnails* thumbnails_ = nullptr;

    bool can_send_ = false;
    QString blocked_text_;
    QString placeholder_;
    QString channel_name_;
    bool dropping_ = false;
    int bottom_margin_ = 12;
    QString typing_;

    int cursor_position_ = 0;
    int selection_start_ = 0;
    int selection_end_ = 0;

    QString caption_;
    std::vector<Completion> entries_;
    int current_ = -1;
    bool completing_mention_ = false;
    bool colon_typed_ = false;

    std::vector<Suggestion> suggestions_;

    // Member names and their IDs, for mentions; names the user picked win over others with the same name.
    QHash<QString, QString> members_;
    QHash<QString, QString> picked_;
    mutable std::optional<QList<QPair<QString, QString>>> wire_names_;
    QHash<QString, QString> names_by_id_;

    // The guild's custom emoji: IDs by name (and by lower case name), names and image hashes by ID.
    QHash<QString, QString> emoji_ids_;
    QHash<QString, QString> emoji_ids_lower_;
    QHash<QString, QString> emoji_names_;
    QHash<QString, QString> emoji_hashes_;
    QSet<QString> animated_emojis_;

    QString origin_;
    QStringList files_;
    QVariantList file_list_;

    QString reply_id_;
    QString reply_author_;
    QColor reply_color_;

    QString editing_id_;
    int editing_revision_ = 0;
    QString editing_original_;

    // Text set by the program, not typed: no draft to save.
    bool loading_ = false;
    QString stashed_draft_;
    QStringList stashed_files_;
};

} // namespace binguschat::ui
