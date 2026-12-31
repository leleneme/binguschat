// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "emoji_data.hpp"
#include "gif_chooser.hpp"
#include "guild_store.hpp"

#include <QAbstractListModel>
#include <QColor>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QVariantList>
#include <QObject>
#include <QtQmlIntegration>

#include <functional>
#include <vector>

namespace binguschat::ui {

// The emoji grid as lines for a list: a heading for each section, then its emoji in rows.
class AvatarStore;

// The custom emoji of the guild an emoji panel opens for, and how the guild shows as their tab.
struct CustomEmojis {
    QString origin;
    QString guild_name;
    QString initials;
    QColor color;
    QString picture;
    std::vector<core::Emoji> emojis;
    AvatarStore* avatars = nullptr;

    // Without a guild, or one without emoji, there are none.
    [[nodiscard]] static CustomEmojis of(const GuildStatePtr& state, AvatarStore* avatars);
};

class EmojiLines : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by EmojiChooser")

public:
    enum Role {
        HEADING = Qt::UserRole + 1,
        TITLE,
        ICON,
        CELLS,
    };

    using QAbstractListModel::QAbstractListModel;

    struct Line {
        bool heading = false;
        QString title;
        QString icon;
        QVariantList cells;
    };

    void set_lines(std::vector<Line> lines);

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

private:
    std::vector<Line> lines_;
};

// What the emoji panel shows and does, for its QML: the emoji by category or found by a search, the
// one in focus, and the skin tone. Every emoji has an index, in the order shown.
class EmojiChooser : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by EmojiPicker")

    Q_PROPERTY(binguschat::ui::EmojiLines* lines READ lines CONSTANT)
    Q_PROPERTY(int columns READ columns CONSTANT)
    Q_PROPERTY(QString query READ query WRITE set_query NOTIFY query_changed)

    // Each category with its icon and title; frequently used only when there are any. The guild's
    // custom emoji come first, with its picture or initials ("custom").
    Q_PROPERTY(QVariantList categories READ categories NOTIFY changed)

    // The category whose section is at the top of the list, or -1 while searching.
    Q_PROPERTY(int category READ category NOTIFY changed)

    // The emoji in focus, or -1; and its picture and names for the footer.
    Q_PROPERTY(int current READ current NOTIFY current_changed)
    Q_PROPERTY(QString current_source READ current_source NOTIFY current_changed)
    Q_PROPERTY(bool current_animated READ current_animated NOTIFY current_changed)
    Q_PROPERTY(QString current_title READ current_title NOTIFY current_changed)
    Q_PROPERTY(QString current_detail READ current_detail NOTIFY current_changed)

    // Counts up when custom emoji pictures arrive, for what asks `picture_of`.
    Q_PROPERTY(int pictures READ pictures NOTIFY pictures_changed)

    Q_PROPERTY(int tone READ tone NOTIFY changed)
    Q_PROPERTY(QVariantList tones READ tones NOTIFY changed)

public:
    // A row's emoji; a page of rows for Page Up and Page Down.
    static constexpr int COLUMNS = 10;
    static constexpr int PAGE_ROWS = 7;

    explicit EmojiChooser(QObject* parent = nullptr);

    [[nodiscard]] EmojiLines* lines() const noexcept;
    [[nodiscard]] static int columns() noexcept;
    [[nodiscard]] QString query() const;
    void set_query(const QString& query);
    [[nodiscard]] QVariantList categories() const;
    [[nodiscard]] int category() const noexcept;
    [[nodiscard]] int current() const noexcept;
    [[nodiscard]] QString current_source() const;
    [[nodiscard]] bool current_animated() const;
    [[nodiscard]] QString current_title() const;
    [[nodiscard]] QString current_detail() const;
    [[nodiscard]] int tone() const noexcept;
    [[nodiscard]] QVariantList tones() const;
    [[nodiscard]] int pictures() const noexcept;

    // Starts over for a guild's custom emoji: no search, the list at the top, nothing in focus.
    void reset(CustomEmojis custom);

    // A custom emoji's picture URL once it is on this device (fetching it if not); else empty.
    Q_INVOKABLE QString picture_of(const QString& hash, int pictures) const;

    // The line where a category's section starts, leaving a search; -1 when it is not shown.
    Q_INVOKABLE int line_of_category(int category);

    // The list's top line changed: the category in view follows.
    Q_INVOKABLE void top_line_changed(int line);

    // Moves the focus by an arrow or page key; the lines to bring into view, "heading" (or -1) and "row".
    Q_INVOKABLE QVariantMap move(int key);

    Q_INVOKABLE void point_at(int index);
    Q_INVOKABLE void pick(int index, bool keep_open);
    Q_INVOKABLE void pick_current(bool keep_open);
    Q_INVOKABLE void choose_tone(int tone);

signals:
    void query_changed();
    void pictures_changed();
    void changed();
    void current_changed();

    // The emoji picked, as text; `keep_open` while Shift was held.
    void chosen(const QString& text, bool keep_open);

    void rebuilt();

    // The panel opened, or should close (Escape, or an emoji picked).
    void opened();
    void close_requested();

private:
    // A standard emoji, or the custom emoji at an index.
    struct Item {
        const emoji::Emoji* emoji = nullptr;
        int custom = -1;
    };

    struct Section {
        int category = 0;
        QString title;
        std::vector<Item> emoji;
        int first = 0;
        int heading_line = 0;
    };

    void rebuild();
    void set_current(int index);
    [[nodiscard]] const Item* item_at(int index) const;
    [[nodiscard]] int section_of(int index) const;
    [[nodiscard]] int line_of(int index) const;

    EmojiLines* lines_;
    QString query_;
    std::vector<Section> sections_;
    std::vector<Item> emoji_;
    std::vector<int> line_categories_;
    CustomEmojis custom_;
    int pictures_ = 0;
    int category_ = -1;
    int current_ = -1;
};

// The emoji and GIF panel as a popup over the window, for its QML. The composer and the reaction picker share it.
class EmojiPicker : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ClientPage")

    Q_PROPERTY(binguschat::ui::EmojiChooser* chooser READ chooser CONSTANT)
    Q_PROPERTY(binguschat::ui::GifChooser* gifs READ gifs CONSTANT)

    // Whether GIFs can be picked too, and whether the panel opens at them.
    Q_PROPERTY(bool with_gifs READ with_gifs NOTIFY shown_changed)
    Q_PROPERTY(bool at_gifs READ at_gifs NOTIFY shown_changed)

    // Set by the QML too, when the popup closes.
    Q_PROPERTY(bool shown READ shown WRITE set_shown NOTIFY shown_changed)

    // In the scene: the popup's bottom left corner, or its bottom right one when `from_right`; it
    // moves to fit in the window.
    Q_PROPERTY(QPointF corner READ corner NOTIFY shown_changed)
    Q_PROPERTY(bool from_right READ from_right NOTIFY shown_changed)

public:
    // Gets what is picked, and whether the panel stays open (Shift was held).
    using Chosen = std::function<void(const QString& text, bool keep_open)>;

    using GifChosen = std::function<void(const GifInfo& gif)>;

    explicit EmojiPicker(Bridge& bridge, QObject* parent = nullptr);

    // Opens the panel for `receiver`, which gets what is picked through `chosen` while it lives. With
    // `gif_chosen` the panel has GIFs too, and shows them first when `at_gifs`.
    void open(QPointF corner, bool from_right, QObject* receiver, CustomEmojis custom, Chosen chosen, GifChosen gif_chosen = { }, bool at_gifs = false);

    [[nodiscard]] EmojiChooser* chooser() const noexcept { return chooser_; }
    [[nodiscard]] GifChooser* gifs() const noexcept { return gifs_; }
    [[nodiscard]] bool with_gifs() const noexcept { return static_cast<bool>(gif_chosen_); }
    [[nodiscard]] bool at_gifs() const noexcept { return at_gifs_; }
    [[nodiscard]] bool shown() const noexcept { return shown_; }
    void set_shown(bool shown);
    [[nodiscard]] QPointF corner() const noexcept { return corner_; }
    [[nodiscard]] bool from_right() const noexcept { return from_right_; }

signals:
    void shown_changed();

private:
    EmojiChooser* chooser_;
    GifChooser* gifs_;
    bool shown_ = false;
    QPointF corner_;
    bool from_right_ = false;
    QPointer<QObject> receiver_;
    Chosen chosen_;
    GifChosen gif_chosen_;
    bool at_gifs_ = false;
};

} // namespace binguschat::ui
