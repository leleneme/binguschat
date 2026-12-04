// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"
#include "completion_panel.hpp"
#include "image_viewer.hpp"

#include <QHash>
#include <QList>
#include <QPlainTextEdit>
#include <QPair>
#include <QPointer>
#include <QStringList>
#include <QWidget>

#include <optional>
#include <vector>

class QDragEnterEvent;
class QImage;
class QDragMoveEvent;
class QHBoxLayout;
class QLabel;
class QMimeData;
class QScrollArea;
class QToolButton;

namespace binguschat::ui {

class AvatarStore;
class EmojiPicker;

// The text box: grows with its text, takes local files dropped or pasted on it as attachments, and
// shows emoji as Twemoji.
class ComposeEdit : public QPlainTextEdit {
    Q_OBJECT

public:
    // At most this many lines show; longer text scrolls.
    static constexpr int MAX_LINES = 10;

    explicit ComposeEdit(QWidget* parent = nullptr);

    // The height of one line of text, with the box's margins: what sits beside it lines up with it.
    [[nodiscard]] int line_height() const noexcept;

signals:
    void files_dropped(const QStringList& paths);
    void image_pasted(const QImage& image);
    void line_height_changed(int height);

protected:
    [[nodiscard]] bool canInsertFromMimeData(const QMimeData* source) const override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void insertFromMimeData(const QMimeData* source) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void fit();

    int line_height_ = 0;
};

// Writes and edits messages at the bottom of the message area. Enter sends, Shift+Enter starts a
// new line, the emoji button opens a picker, "@" suggests members and ":" and two letters suggest
// emoji shortcodes (and ":name:" becomes the emoji), Up in an empty box edits the user's last
// message, and Escape stops editing or replying. Mentions are written as @Name and sent as
// <@member-id>; emoji are sent as the emoji themselves.
class Composer : public QWidget {
    Q_OBJECT

public:
    // The guild's limit on a message's length, in code points; and on files per message.
    static constexpr int MAX_LENGTH = 4000;
    static constexpr int MAX_FILES = 10;

    explicit Composer(QWidget* parent = nullptr);

    // The channel messages go to: its name, whether the user may send there, and the guild's members
    // for mentions. Without send_messages, the composer says so instead.
    void set_channel(const GuildStatePtr& state, const QString& channel_id);

    [[nodiscard]] ComposeEdit* editor() const noexcept;

    // The pictures suggested members show; the user's own comes from the account.
    void set_avatars(AvatarStore* avatars);
    void set_self_avatar(const QString& file);

    // The list of suggestions over the box.
    [[nodiscard]] CompletionPanel* completions() const noexcept;

    // The text as it would be sent (mentions as <@member-id>). While editing, the draft put aside.
    [[nodiscard]] QString draft() const;
    void set_draft(const QString& content);

    // Files to send with the message; while editing, those put aside with the draft.
    [[nodiscard]] QStringList files() const;
    void add_files(const QStringList& paths);

    // Where pasted pictures are saved; without one they go to the system's temporary folder.
    void set_paste_directory(const QString& directory);

    // Local files in a drag, or none when it holds anything else.
    [[nodiscard]] static QStringList dropped_files(const QMimeData* data);

    // Files are being dragged over the channel: the field says where they would go.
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

    // Something the user should know, for the status bar.
    void notice(const QString& message);

    void field_height_changed(int height);

    // The view button on an attached picture: the page opens it in the image viewer.
    void picture_requested(const ViewedPicture& picture);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void attach_image(const QImage& image);

    void submit();
    void update_state();
    void update_completion();
    [[nodiscard]] bool update_mention_completion();
    void update_shortcode_completion();
    void show_completions(const QString& caption, std::vector<Completion> entries);
    void hide_completions();
    void place_completions();
    void pick(const Completion& completion);
    void complete(const QString& name, const QString& id);
    void complete_shortcode(const QString& name);
    void convert_shortcode();
    void remove_file(const QString& path);
    void rebuild_files();
    void fit_files();
    void open_emoji_picker();

    ComposeEdit* edit_ = nullptr;
    QToolButton* attach_ = nullptr;
    QToolButton* emoji_button_ = nullptr;
    EmojiPicker* emoji_picker_ = nullptr;
    QString paste_directory_;
    QWidget* box_ = nullptr;
    QLabel* drop_hint_ = nullptr;
    QScrollArea* files_box_ = nullptr;
    QHBoxLayout* files_layout_ = nullptr;
    QWidget* editing_bar_ = nullptr;
    QWidget* reply_bar_ = nullptr;
    QLabel* reply_label_ = nullptr;
    QLabel* counter_ = nullptr;
    QLabel* blocked_ = nullptr;

    CompletionPanel* completions_ = nullptr;
    QPointer<QWidget> completions_window_;
    bool completing_mention_ = false;
    bool colon_typed_ = false;

    // Members the panel suggests, by name or username.
    struct Suggestion {
        QString id;
        QString name;
        QString username;
        QString issuer;
        QString avatar;
        bool self = false;
    };

    mutable std::optional<QList<QPair<QString, QString>>> wire_names_;
    std::vector<Suggestion> suggestions_;

    // Member names and their IDs, for mentions; names the user picked win over others with the same name.
    QHash<QString, QString> members_;
    QHash<QString, QString> picked_;
    QHash<QString, QString> names_by_id_;

    QString origin_;
    QString channel_name_;
    QStringList files_;

    QString reply_id_;

    QString editing_id_;
    int editing_revision_ = 0;
    QString editing_original_;

    // Text set by the program, not typed: no draft to save.
    bool loading_ = false;
    QString stashed_draft_;
    QStringList stashed_files_;
};

} // namespace binguschat::ui
