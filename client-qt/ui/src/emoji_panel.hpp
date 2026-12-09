// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "emoji_data.hpp"

#include <QAbstractListModel>
#include <QPoint>
#include <QVariantList>
#include <QWidget>
#include <QtQmlIntegration>

#include <vector>

class QQuickWidget;

namespace binguschat::ui {

// The emoji grid as lines for a list: a heading for each section, then its emoji in rows.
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
    QML_UNCREATABLE("Made by EmojiPanel")

    Q_PROPERTY(binguschat::ui::EmojiLines* lines READ lines CONSTANT)
    Q_PROPERTY(int columns READ columns CONSTANT)
    Q_PROPERTY(QString query READ query WRITE set_query NOTIFY query_changed)

    // Each category with its icon and title; frequently used only when there are any.
    Q_PROPERTY(QVariantList categories READ categories NOTIFY changed)

    // The category whose section is at the top of the list, or -1 while searching.
    Q_PROPERTY(int category READ category NOTIFY changed)

    // The emoji in focus, or -1; and its picture and names for the footer.
    Q_PROPERTY(int current READ current NOTIFY current_changed)
    Q_PROPERTY(QString current_source READ current_source NOTIFY current_changed)
    Q_PROPERTY(QString current_title READ current_title NOTIFY current_changed)
    Q_PROPERTY(QString current_detail READ current_detail NOTIFY current_changed)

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
    [[nodiscard]] QString current_title() const;
    [[nodiscard]] QString current_detail() const;
    [[nodiscard]] int tone() const noexcept;
    [[nodiscard]] QVariantList tones() const;

    // Starts over: no search, the list at the top, nothing in focus.
    void reset();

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
    void changed();
    void current_changed();

    // The emoji picked, as text; `keep_open` while Shift was held.
    void chosen(const QString& text, bool keep_open);

    void rebuilt();

    // The panel opened, or should close (Escape, or an emoji picked).
    void opened();
    void close_requested();

private:
    struct Section {
        int category = 0;
        QString title;
        std::vector<const emoji::Emoji*> emoji;
        int first = 0;
        int heading_line = 0;
    };

    void rebuild();
    void set_current(int index);
    [[nodiscard]] const emoji::Emoji* emoji_at(int index) const;
    [[nodiscard]] int section_of(int index) const;
    [[nodiscard]] int line_of(int index) const;

    EmojiLines* lines_;
    QString query_;
    std::vector<Section> sections_;
    std::vector<const emoji::Emoji*> emoji_;
    std::vector<int> line_categories_;
    int category_ = -1;
    int current_ = -1;
};

// The emoji panel as a popup: tabs at its top (only emoji for now), a search, the emoji by category,
// the ones used most and a choice of skin tone. The composer and the reaction picker share it.
class EmojiPanel : public QWidget {
    Q_OBJECT

public:
    explicit EmojiPanel(QWidget* parent = nullptr);
    ~EmojiPanel() override;

    // Shows the panel with its bottom-left corner at `corner`, or where it fits on the screen.
    void open_at(const QPoint& corner);

signals:
    void chosen(const QString& text, bool keep_open);

protected:
    void showEvent(QShowEvent* event) override;

private:
    EmojiChooser* chooser_;
    QQuickWidget* quick_;
};

} // namespace binguschat::ui
