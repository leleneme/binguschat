// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "image_viewer.hpp"

#include <QPointer>
#include <QStringList>
#include <QWidget>

class QMimeData;
class QQuickWidget;

namespace binguschat::ui {

class AvatarStore;
class ComposeBox;
class EmojiPanel;

// Writes and edits messages at the bottom of the message area, drawn in QML; see ComposeBox. The
// suggestions show over the messages, and the emoji button opens the emoji panel.
class Composer : public QWidget {
    Q_OBJECT

public:
    explicit Composer(QWidget* parent = nullptr);
    ~Composer() override;

    // The channel messages go to: its name, whether the user may send there, and the guild's members
    // for mentions. Without send_messages, the composer says so instead.
    void set_channel(const GuildStatePtr& state, const QString& channel_id);

    // What takes the keyboard focus.
    [[nodiscard]] QWidget* editor() const noexcept;
    void focus_editor();

    [[nodiscard]] bool can_send() const noexcept;

    void set_avatars(AvatarStore* avatars);
    void set_self_avatar(const QString& file);

    // The suggestions over the messages; null until first shown.
    [[nodiscard]] QWidget* completions() const noexcept;

    // The text as typed; setting it is as if the user typed it.
    [[nodiscard]] QString text() const;
    void set_text(const QString& text);

    // The text as it would be sent (mentions as <@member-id>). While editing, the draft put aside.
    [[nodiscard]] QString draft() const;
    void set_draft(const QString& content);

    // Files to send with the message; while editing, those put aside with the draft.
    [[nodiscard]] QStringList files() const;
    void add_files(const QStringList& paths);

    void set_paste_directory(const QString& directory);

    // Local files in a drag, or none when it holds anything else.
    [[nodiscard]] static QStringList dropped_files(const QMimeData* data);

    void set_dropping(bool dropping);
    void clear_files();

    // Puts the draft aside and edits a message; saving or Escape brings the draft back.
    void start_edit(const QString& message_id, const QString& content, int revision);
    void cancel_edit();
    [[nodiscard]] bool editing() const noexcept;
    [[nodiscard]] QString editing_id() const;

    // The next message sent replies to this one; a bar above the field says to whom, until the reply
    // is sent or cancelled. Does nothing while editing.
    void start_reply(const QString& message_id, const QString& author, const QColor& author_color);
    void cancel_reply();
    [[nodiscard]] QString reply_id() const;

    // The field's height with one line, and the room below it, which the page sets so the field's top
    // lines up with the account bar beside it.
    [[nodiscard]] int field_height() const;
    void set_bottom_margin(int margin);

    // Who else is typing, as styled text: shown over the field.
    void set_typing(const QString& typing);
    [[nodiscard]] QString typing() const;

    // Writes a mention to the member as @Name; sent as <@member-id>.
    [[nodiscard]] QString to_wire(const QString& text) const;
    [[nodiscard]] QString from_wire(const QString& content);

signals:
    // `reply_to` is the message answered, or empty.
    void send_requested(const QString& content, const QStringList& files, const QString& reply_to);
    void edit_requested(const QString& message_id, const QString& content, int revision);

    // Up in an empty box: the page finds the user's last message and calls start_edit.
    void edit_last_requested();

    // The text changed; the page saves it as a draft after a pause.
    void draft_changed();

    void notice(const QString& message);

    void field_height_changed(int height);

    // The view button on an attached picture: the page opens it in the image viewer.
    void picture_requested(const ViewedPicture& picture);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void update_completions();
    void place_completions();
    void open_emoji_panel();

    ComposeBox* box_;
    QQuickWidget* quick_;
    QPointer<QQuickWidget> completions_;
    QWidget* completions_window_ = nullptr;
    EmojiPanel* emoji_panel_ = nullptr;
};

} // namespace binguschat::ui
