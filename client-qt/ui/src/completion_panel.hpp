// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QFrame>
#include <QString>

#include <vector>

namespace binguschat::ui {

class AvatarStore;

namespace emoji {
    struct Emoji;
}

// One suggestion. `value` is what picking it inserts; a member shows `label` and `detail` beside the
// avatar, an emoji shows its picture, `label` and `detail`.
struct Completion {
    QString value;
    QString label;
    QString detail;

    QString key;
    QString issuer;
    QString avatar;
    bool self = false;

    const emoji::Emoji* emoji = nullptr;
};

// A list of suggestions over the composer, drawn inside the window so the text box keeps the keyboard.
class CompletionPanel : public QFrame {
    Q_OBJECT

public:
    static constexpr int MAX_ROWS = 10;

    explicit CompletionPanel(QWidget* parent = nullptr);

    void set_avatars(AvatarStore* avatars);
    void set_self_avatar(const QString& file);

    // Shows the entries under a caption, the first highlighted.
    void set_completions(const QString& caption, std::vector<Completion> entries);

    // Moves the highlight, wrapping around.
    void move_current(int delta);

    [[nodiscard]] const Completion* current_completion() const;
    [[nodiscard]] int row_count() const noexcept;

    [[nodiscard]] QSize sizeHint() const override;

signals:
    void picked(const Completion& completion);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    [[nodiscard]] int row_at(const QPoint& position) const;
    [[nodiscard]] QRect row_rect(int row) const;
    void paint_row(QPainter& painter, const Completion& entry, const QRect& rect, bool current);

    AvatarStore* avatars_ = nullptr;
    QString self_avatar_;

    QString caption_;
    std::vector<Completion> entries_;
    int current_ = -1;
};

} // namespace binguschat::ui
