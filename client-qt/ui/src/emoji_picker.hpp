// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "emoji_data.hpp"

#include <QFrame>
#include <QHash>
#include <QObject>
#include <QString>

#include <vector>

class QAction;
class QLabel;
class QLineEdit;
class QListView;

namespace binguschat::ui {

class CategoryButton;
class ElidedLabel;
class EmojiModel;
class PictureButton;

// What the picker remembers: the emoji used most, and the skin tone chosen. Shared by every picker;
// the window saves its changes as settings and restores them when they arrive.
class EmojiPreferences : public QObject {
    Q_OBJECT

public:
    static constexpr std::size_t MAX_RECENT = 24;

    [[nodiscard]] static EmojiPreferences& instance();

    // 0 is the default yellow; 1 to 5 are light to dark.
    [[nodiscard]] int skin_tone() const noexcept;
    void set_skin_tone(int tone);

    // Most used first.
    [[nodiscard]] const std::vector<const emoji::Emoji*>& frequent() const noexcept;
    void used(const emoji::Emoji& emoji);

    void restore(const QHash<QString, QString>& settings);

signals:
    void setting_changed(const QString& key, const QString& value);

private:
    EmojiPreferences() = default;

    std::vector<const emoji::Emoji*> frequent_;
    std::vector<int> counts_;
    int skin_tone_ = 0;
};

// A fixed-size popup with every emoji by category, a search, the ones used most, and a choice of skin
// tone.
class EmojiPicker : public QFrame {
    Q_OBJECT

public:
    explicit EmojiPicker(QWidget* parent = nullptr);

    // Shows the picker with its bottom-left corner at `corner`, or where it fits on the screen.
    void open_at(const QPoint& corner);

signals:
    // The emoji picked, as text; `keep_open` while Shift was held.
    void chosen(const QString& text, bool keep_open);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void build_tone_chooser();
    void open_tone_chooser();
    void update_search_icon();
    void rebuild();
    void scroll_to_section(int section);
    void update_section();
    void show_current();
    void pick(const QModelIndex& index);
    void move_current(int key);

    QLineEdit* search_ = nullptr;
    QListView* view_ = nullptr;
    EmojiModel* model_ = nullptr;
    QAction* search_icon_ = nullptr;
    PictureButton* tone_button_ = nullptr;
    QFrame* tone_chooser_ = nullptr;
    QLabel* preview_ = nullptr;
    ElidedLabel* name_ = nullptr;
    ElidedLabel* shortcode_ = nullptr;

    std::vector<CategoryButton*> categories_;
    std::vector<PictureButton*> tones_;
};

} // namespace binguschat::ui
