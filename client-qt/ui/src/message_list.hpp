// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "message_model.hpp"
#include "message_text.hpp"
#include "video_player.hpp"

#include <QCache>
#include <QColor>
#include <QFont>
#include <QHash>
#include <QObject>
#include <QPointF>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

class QQuickItem;

namespace binguschat::ui {

class MessageList : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by MessageView")

    Q_PROPERTY(binguschat::ui::MessageModel* model READ model CONSTANT)

    // How the text is laid out and drawn; the QML sets these from the design tokens.
    Q_PROPERTY(int text_width READ text_width WRITE set_text_width NOTIFY texts_changed)
    Q_PROPERTY(QFont text_font READ text_font WRITE set_text_font NOTIFY texts_changed)
    Q_PROPERTY(QColor text_color READ text_color WRITE set_text_color NOTIFY texts_changed)
    Q_PROPERTY(QColor quiet_color READ quiet_color WRITE set_quiet_color NOTIFY texts_changed)
    Q_PROPERTY(QColor link_color READ link_color WRITE set_link_color NOTIFY texts_changed)
    Q_PROPERTY(QColor line_color READ line_color WRITE set_line_color NOTIFY texts_changed)
    Q_PROPERTY(QColor surface_color READ surface_color WRITE set_surface_color NOTIFY texts_changed)
    Q_PROPERTY(QColor selection_color READ selection_color WRITE set_selection_color NOTIFY texts_changed)
    Q_PROPERTY(QColor on_selection_color READ on_selection_color WRITE set_on_selection_color NOTIFY texts_changed)

    // What rows measure besides their text, from the tokens and the QML's own labels, for height_of().
    Q_PROPERTY(QVariantMap row_metrics READ row_metrics WRITE set_row_metrics NOTIFY texts_changed)

    // Raised when the rows' heights change. While the width keeps changing, as when the window is
    // resized, only once it holds still: rows off the view keep their old heights until then.
    Q_PROPERTY(qint64 layout_generation READ layout_generation NOTIFY heights_changed)

    // The row the user is acting on (a menu, an edit), and the one highlighted for a moment.
    Q_PROPERTY(QString current_key READ current_key WRITE set_current_key NOTIFY current_key_changed)
    Q_PROPERTY(QString flash_key READ flash_key NOTIFY flash_key_changed)
    Q_PROPERTY(bool has_selection READ has_selection NOTIFY selection_changed)

    // Messages found away from their channel, to choose from: the list starts at the top, and a click
    // on a message chooses it.
    Q_PROPERTY(bool browsing READ browsing CONSTANT)

    // Plays the videos in the messages, or null where they cannot play.
    Q_PROPERTY(binguschat::ui::VideoPlayer* video READ video CONSTANT)

    // A line over the messages about loading them, or empty; `status_failed` when it is a failure.
    Q_PROPERTY(QString status READ status NOTIFY status_changed)
    Q_PROPERTY(bool status_failed READ status_failed NOTIFY status_changed)

    Q_PROPERTY(int double_click_interval READ double_click_interval CONSTANT)
    Q_PROPERTY(int drag_distance READ drag_distance CONSTANT)
    Q_PROPERTY(int wheel_lines READ wheel_lines CONSTANT)

public:
    explicit MessageList(QObject* parent = nullptr, bool browsing = false);

    [[nodiscard]] MessageModel* model() const noexcept;

    void clear();

    // With `reveal`, the view scrolls to that message, when it is there, instead of keeping its place.
    void set_messages(const ChannelMessagesPtr& messages, const QString& reveal);

    void set_links(LinkedImages* links);

    // Before the view is made.
    void set_video(VideoPlayer* video) { video_ = video; }
    [[nodiscard]] VideoPlayer* video() const noexcept { return video_; }

    void set_found(const QList<FoundMessage>& messages, bool more, const QRegularExpression& highlight = { });

    [[nodiscard]] bool browsing() const noexcept { return browsing_; }

    [[nodiscard]] const QString& status() const noexcept { return status_; }
    [[nodiscard]] bool status_failed() const noexcept { return status_failed_; }
    void set_status(const QString& status, bool failed);

    // Scrolls to a loaded message: to the middle, highlighted for a moment; or just into view.
    void reveal(const QString& key);
    void select(const QString& key);

    [[nodiscard]] int text_width() const noexcept;
    void set_text_width(int width);
    [[nodiscard]] QFont text_font() const;
    void set_text_font(const QFont& font);
    [[nodiscard]] QColor text_color() const { return text_color_; }
    [[nodiscard]] QColor quiet_color() const { return quiet_color_; }
    [[nodiscard]] QColor link_color() const { return link_color_; }
    [[nodiscard]] QColor line_color() const { return line_color_; }
    [[nodiscard]] QColor surface_color() const { return surface_color_; }
    [[nodiscard]] QColor selection_color() const { return selection_color_; }
    [[nodiscard]] QColor on_selection_color() const { return on_selection_color_; }
    void set_text_color(const QColor& color);
    void set_quiet_color(const QColor& color);
    void set_link_color(const QColor& color);
    void set_line_color(const QColor& color);
    void set_surface_color(const QColor& color);
    void set_selection_color(const QColor& color);
    void set_on_selection_color(const QColor& color);
    [[nodiscard]] QVariantMap row_metrics() const;

    // How the texts draw their custom emoji.
    void set_custom_image(MessageText::CustomImage image);
    void custom_images_changed();
    [[nodiscard]] qint64 layout_generation() const noexcept;
    void set_row_metrics(const QVariantMap& metrics);

    [[nodiscard]] QString current_key() const;
    void set_current_key(const QString& key);
    [[nodiscard]] QString flash_key() const;

    // The row's text laid out at the text width; null when it has none.
    [[nodiscard]] std::shared_ptr<const MessageText> text_of(const QString& key) const;

    [[nodiscard]] std::optional<MessageText::Range> selection_of(const QString& key) const;

    [[nodiscard]] bool has_selection() const noexcept;

    [[nodiscard]] static int double_click_interval();
    [[nodiscard]] static int drag_distance();
    [[nodiscard]] static int wheel_lines();

    // The selected text, from the first message to the last: one message's part alone, or
    // "[time] Author: text" lines.
    [[nodiscard]] QString selected_text() const;

    Q_INVOKABLE int index_of(const QString& key) const;
    Q_INVOKABLE QString key_at(int index) const;

    // Whether the row is a message, unsent or not, or a pin entry: one the keyboard can focus.
    Q_INVOKABLE bool is_entry(int index) const;

    // How tall the row is, for every row before its QML is made, so the view knows its whole height.
    Q_INVOKABLE int height_of(const QString& key) const;

    void scroll_to_bottom();

    // A message's text and the names of its attachments.
    [[nodiscard]] static QString plain_text(const MessageRow& row);

    // What is under `point` in a row's text (relative to its top left): a link's "url" and whether
    // it is "masked", or a hidden "spoiler"'s index; the "tip" of a custom emoji. Empty when nothing is.
    Q_INVOKABLE QVariantMap hit(const QString& key, QPointF point) const;

    // The links and hidden spoilers in a row's text, in reading order: what hit() gives for each,
    // with the place of its first line ("x", "y", "width", "height").
    Q_INVOKABLE QVariantList targets(const QString& key) const;

    // What a screen reader says for a row: who wrote it, when, and what it says.
    Q_INVOKABLE QString spoken(const QString& key) const;

    // Tab was pressed in the view, which keeps it when the focused message has another control to
    // move to; otherwise focus moves on to the next widget.
    Q_INVOKABLE bool tab(bool forward);

    // Says focus_entered when `item` gets the focus from the keyboard.
    Q_INVOKABLE void watch_focus(QQuickItem* item);
    Q_INVOKABLE void keep_tab();

    // The character boundary at `point` in a row's text, or -1. With `clamp`, points above or below
    // the text give its start or end, and rows without text give 0.
    Q_INVOKABLE int position(const QString& key, QPointF point, bool clamp, bool on_character = false) const;

    Q_INVOKABLE void press(const QString& key, int position, bool extend);
    Q_INVOKABLE void extend(const QString& key, int position);

    // Selects the word, or with `block` the block, around a position.
    Q_INVOKABLE bool select_unit(const QString& key, int position, bool block);
    Q_INVOKABLE bool selection_contains(const QString& key, int position) const;
    Q_INVOKABLE void clear_selection();
    Q_INVOKABLE void copy() const;

    Q_INVOKABLE void reveal_spoiler(const QString& key, int spoiler);
    Q_INVOKABLE void open_link(const QString& url, bool masked);

    // The user scrolled near either end.
    Q_INVOKABLE void near_top();
    Q_INVOKABLE void near_bottom();

    // The user scrolled to the bottom of the space kept for newer messages.
    Q_INVOKABLE void to_latest();

    // Clicks, by row key; points are in the view.
    Q_INVOKABLE void click_attachment(const QString& key, int attachment);

    Q_INVOKABLE void save_attachment(const QString& key, int attachment);

    // Plays its video, loads the picture when it waits for that, else opens the link.
    Q_INVOKABLE void click_embed_picture(const QString& key, int embed);
    Q_INVOKABLE void toggle_saved_gif(const QString& key, int attachment);
    Q_INVOKABLE void click_author(const QString& key, QPointF point);
    Q_INVOKABLE void open_author(const QString& key);
    Q_INVOKABLE void click_reply(const QString& key);
    Q_INVOKABLE void click_reaction(const QString& key, int reaction, QPointF point);
    Q_INVOKABLE void request_menu(const QString& key, const QString& link, QPointF point);
    Q_INVOKABLE void choose(const QString& key);

signals:
    void status_changed();
    void texts_changed();

    // Custom emoji pictures arrived: the texts draw again.
    void pictures_changed();
    void heights_changed();
    void selection_changed();
    void current_key_changed();
    void flash_key_changed();

    // Around a change of rows, so the view can keep its place: whether newer history was missing
    // before and is now.
    void replacing();
    void replaced(const QString& reveal, bool had_newer, bool has_newer);
    void cleared();

    void reveal_requested(const QString& key, bool center);
    void bottom_requested();

    void tab_pressed(bool forward);

    void focus_entered();

    // The wheel turned by `notches`, or a touchpad moved by `pixels`.
    void wheeled(qreal notches, qreal pixels);

    void older_requested();
    void newer_requested();
    void latest_requested();
    void attachment_clicked(const QString& attachment_id, const QString& hash, const QString& filename);
    void picture_clicked(const QString& key, int attachment);
    void video_clicked(const binguschat::ui::VideoSource& video);
    void author_clicked(const QString& member_id, QPointF point);
    void author_opened(const QString& member_id);
    void reply_clicked(const QString& message_id, const QString& cursor);
    void pins_requested();
    void reaction_clicked(const QString& message_id, const QString& emoji, bool add);
    void add_reaction_clicked(const QString& message_id, QPointF point);
    void menu_requested(const QString& key, const QString& link, QPointF point);
    void link_opened(const QString& url, bool masked);
    void chosen(const QString& message_id);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Cursor {
        QString key;
        int position = 0;

        bool operator==(const Cursor&) const = default;
    };

    struct Laid {
        quint64 version = 0;
        quint64 generation = 0;
        qsizetype revealed = 0;
        std::shared_ptr<const MessageText> text;
    };

    struct Height {
        quint64 version = 0;
        quint64 generation = 0;
        qsizetype revealed = 0;
        int value = 0;
    };

    // Layouts are cheap to rebuild; keeping every row's would grow with the history.
    static constexpr int MAX_LAID_TEXTS = 300;

    [[nodiscard]] const MessageRow* row_of(const QString& key) const;
    [[nodiscard]] int measure(const MessageRow& row) const;
    [[nodiscard]] int metric(const char* name) const;
    void texts_invalid();
    void heights_invalid();
    void change(QColor& field, const QColor& color);
    void sync_selection();

    // The height of a video's box in a column `room` wide, as MessageStage.video_size().
    [[nodiscard]] int video_height(QSize size, int room) const;

    MessageModel* model_;
    VideoPlayer* video_ = nullptr;
    bool browsing_ = false;
    QString status_;
    bool status_failed_ = false;
    QTimer flash_timer_;

    int text_width_ = 400;
    QFont font_;
    QColor text_color_;
    QColor quiet_color_;
    QColor link_color_;
    QColor line_color_;
    QColor surface_color_;
    QColor selection_color_;
    QColor on_selection_color_;

    // Raised whenever the width, font or colors change, which lays every text out again.
    quint64 generation_ = 1;
    quint64 height_generation_ = 1;
    QTimer width_settled_;
    mutable QCache<QString, Laid> texts_ { MAX_LAID_TEXTS };
    mutable QHash<QString, Height> heights_;
    QVariantMap row_metrics_;
    QHash<QString, QSet<int>> revealed_;

    std::optional<Cursor> anchor_;
    std::optional<Cursor> focus_;
    QHash<QString, MessageText::Range> selection_;
    MessageText::CustomImage custom_image_;

    QString current_key_;
    bool tab_kept_ = false;
    QString flash_key_;
};

} // namespace binguschat::ui
