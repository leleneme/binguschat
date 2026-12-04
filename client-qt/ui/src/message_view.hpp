// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"
#include "image_viewer.hpp"
#include "message_text.hpp"

#include <QHash>
#include <QElapsedTimer>
#include <QListView>
#include <QPixmap>
#include <QSet>
#include <QStyledItemDelegate>

#include <memory>
#include <optional>
#include <vector>

class QTimer;

namespace binguschat::ui {

class AttachmentPreviews;
class AvatarStore;
class MessageModel;
class PreviewAnimations;
struct AttachmentRow;
struct MessageRow;

// Paints message rows: a day line, the avatar and name at the start of a group, the formatted text, attachments, and why an unsent message failed. Heights depend on the view's
// width and are cached per row version.
class MessageDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    explicit MessageDelegate(QListView* view);

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    // The attachment drawn under `point` (viewport coordinates) in the row at `option.rect`; -1 if none.
    [[nodiscard]] int attachment_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const;

    // Whether `point` is on the avatar or the name of the row's author (a group's first message).
    [[nodiscard]] bool author_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const;

    // Whether `point` is on the line above a reply that shows the message it answers, or on a pin
    // entry's link to the pinned message.
    [[nodiscard]] bool reply_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const;

    // Whether `point` is on a pin entry's link to the channel's pins.
    [[nodiscard]] bool pins_link_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const;

    // The reaction chip under `point`: its index in the row's reactions, their count for the add
    // button after them, or -1.
    [[nodiscard]] int reaction_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const;

    // The link or hidden spoiler drawn under `point` (viewport coordinates) in the row at `option.rect`.
    [[nodiscard]] std::optional<MessageText::Hit> text_hit(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const;

    // The character position nearest `point` (viewport coordinates) in the row's text; with `clamp`,
    // points above or below the text give its start or end, and rows without text give 0.
    [[nodiscard]] std::optional<int> text_position(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point, bool clamp,
        bool on_character = false) const;

    // The row's text laid out; null when it has none.
    [[nodiscard]] std::shared_ptr<const MessageText> text_of(const QStyleOptionViewItem& option, const MessageRow& row) const;

    // The selected part of each message's text, by row key; rows with one do not draw their selected state.
    void set_selection(QHash<QString, MessageText::Range> selection);

    // Shows a message's spoiler until the view is cleared or the message leaves it.
    void reveal(const QString& key, int spoiler);

    // Highlights a message for a moment; an empty key ends it.
    void flash(const QString& key);

    bool helpEvent(QHelpEvent* event, QAbstractItemView* view, const QStyleOptionViewItem& option, const QModelIndex& index) override;

    void clear_cache();
    void clear_spoilers();
    void forget(const QString& key);

    // How many rows' heights are kept, for tests.
    [[nodiscard]] std::size_t cached_heights() const noexcept;

    // The user's own avatar file, for their messages; empty for initials.
    void set_self_avatar(const QString& file);

    // Where everyone else's avatars come from.
    void set_avatars(AvatarStore* avatars);

    // Where pictures sent in the channel come from, and the guild they are in.
    void set_previews(AttachmentPreviews* previews, const QString& origin);

private:
    void paint_preview(QPainter* painter, const QStyleOptionViewItem& option, const AttachmentRow& attachment, QRect box) const;

    // Measures a row, and paints it when `painter` is set. Returns the height.
    int layout(QPainter* painter, const QStyleOptionViewItem& option, const MessageRow& row, QRect rect, std::vector<QRect>* attachments,
        std::vector<QRect>* author = nullptr, QRect* text_area = nullptr, QRect* reply = nullptr, std::vector<QRect>* reactions = nullptr,
        QRect* pins = nullptr) const;

    // A pin entry's line from `y` on, with its links' places; returns where it ends.
    int layout_pin(QPainter* painter, const QStyleOptionViewItem& option, const MessageRow& row, QRect rect, int y, std::vector<QRect>* author,
        QRect* reply, QRect* pins) const;

    [[nodiscard]] std::shared_ptr<const MessageText> text_for(const QStyleOptionViewItem& option, const MessageRow& row, int width) const;

    struct Height {
        quint64 version = 0;
        int width = 0;
        int height = 0;
    };

    struct Laid {
        quint64 version = 0;
        int width = 0;
        std::size_t palette = 0;
        qsizetype revealed = 0;
        std::shared_ptr<const MessageText> text;
    };

    QListView* view_;
    mutable QHash<QString, Height> heights_;
    mutable QHash<QString, Laid> texts_;
    QHash<QString, QSet<int>> revealed_;
    QHash<QString, MessageText::Range> selection_;
    QString flash_;
    QString self_avatar_;
    AvatarStore* avatars_ = nullptr;
    AttachmentPreviews* previews_ = nullptr;
    PreviewAnimations* animations_ = nullptr;
    QString origin_;
};

// The open channel's messages, newest at the bottom. It stays at the bottom while the user is there,
// keeps the first visible message in place when history loads above, and asks for older or newer
// history when either end comes into view. Rows dropped from the bottom leave their height behind,
// so the scroll bar keeps its size and place while they are paged in again.
class MessageView : public QListView {
    Q_OBJECT

public:
    explicit MessageView(QWidget* parent = nullptr);

    [[nodiscard]] MessageModel* messages() const noexcept;

    // Another channel: forget the old rows and start at the bottom.
    void clear_messages();

    void set_guild(const GuildStatePtr& state);
    // With `reveal`, the view scrolls to that message, when it is there, instead of keeping its place.
    void set_messages(const ChannelMessagesPtr& messages, const QString& reveal = { });

    // Scrolls to a loaded message and highlights it for a moment.
    void reveal(const QString& key);

    // The account's downloaded avatar, shown on the user's own messages; empty for initials.
    void set_self_avatar(const QString& file);

    // Members' avatars, fetched as their messages come into view.
    void set_avatars(AvatarStore* avatars);

    // Pictures sent in the channel, fetched as their messages come into view.
    void set_previews(AttachmentPreviews* previews);

    [[nodiscard]] bool at_bottom() const noexcept;

    [[nodiscard]] MessageDelegate* delegate() const noexcept;
    void scroll_to_bottom();

    // The link under `point` (viewport coordinates); empty when there is none or a spoiler hides it.
    [[nodiscard]] QString link_at(QPoint point) const;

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
    void attachment_clicked(const QString& attachment_id, const QString& filename);
    void picture_clicked(const ViewedPicture& picture);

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

    // The button after a message's reactions was clicked, at `global`: choose another emoji.
    void add_reaction_clicked(const QString& message_id, QPoint global);

protected:
    void updateGeometries() override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void dataChanged(const QModelIndex& top_left, const QModelIndex& bottom_right, const QList<int>& roles = { }) override;
    void rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end) override;

private:
    // A place in a message's text.
    struct Cursor {
        QString key;
        int position = 0;

        bool operator==(const Cursor&) const = default;
    };

    void check_older();
    void check_newer();

    // From the bottom of `row` to the bottom of the last row, in pixels.
    [[nodiscard]] int space_below(int row) const;
    [[nodiscard]] QStyleOptionViewItem option_for(const QModelIndex& index) const;

    // The place under `point`; with `clamp`, the nearest one for points off the text.
    [[nodiscard]] std::optional<Cursor> cursor_at(QPoint point, bool clamp, bool on_character = false) const;
    [[nodiscard]] bool selection_contains(const Cursor& cursor) const;
    bool select_unit(QPoint point);
    void extend_selection(QPoint point);
    void sync_selection();
    void scroll_selecting();
    [[nodiscard]] int attachment_under(QPoint point, QModelIndex* index) const;
    [[nodiscard]] bool author_under(QPoint point, QModelIndex* index) const;
    [[nodiscard]] bool reply_under(QPoint point, QModelIndex* index) const;
    [[nodiscard]] bool pins_link_under(QPoint point) const;
    [[nodiscard]] int reaction_under(QPoint point, QModelIndex* index) const;
    [[nodiscard]] std::optional<MessageText::Hit> text_under(QPoint point, QModelIndex* index) const;
    void open_link(const QString& url, bool confirm);

    MessageModel* model_ = nullptr;
    MessageDelegate* delegate_ = nullptr;
    AttachmentPreviews* previews_ = nullptr;

    // The user is at the bottom: new messages keep it there.
    bool stick_ = true;

    // Room kept below the last row for the newer rows that were dropped, in pixels.
    int newer_space_ = 0;

    // The scroll range is being rebuilt: the values it passes through are not the user's.
    bool adjusting_ = false;

    // An author click waits out the double-click interval before it is reported.
    QTimer* author_timer_ = nullptr;
    QString pending_author_;
    QPoint pending_point_;

    // Text selection: where the press started and where the pointer is, and the part of each
    // message between them.
    std::optional<Cursor> anchor_;
    std::optional<Cursor> focus_;
    QHash<QString, MessageText::Range> selection_;
    QPoint press_point_;
    QPoint last_point_;
    bool pressed_ = false;
    bool dragged_ = false;
    QTimer* scroll_timer_ = nullptr;
    QTimer* flash_timer_ = nullptr;

    // A double click selected a word; a click soon after it selects the block.
    QElapsedTimer word_clicked_;
    QPoint word_point_;

    // The release that ends a double click is not a click.
    bool ignore_release_ = false;

    // The reaction chip under the pointer, by row key and index, to repaint as it changes.
    QString hovered_row_;
    int hovered_reaction_ = -1;
};

} // namespace binguschat::ui
