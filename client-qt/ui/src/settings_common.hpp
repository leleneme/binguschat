// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QDateTime>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QString>
#include <QStyledItemDelegate>

#include <initializer_list>
#include <optional>

class QFrame;
class QPushButton;
class QWidget;

namespace binguschat::ui {

// The ID server's limits (ID spec §2 and §10).
inline constexpr int MAX_DISPLAY_NAME = 64;
inline constexpr int MAX_BIO = 300;
inline constexpr qsizetype MAX_AVATAR_BYTES = 5 * 1024 * 1024;
inline constexpr int AVATAR_SIDE = 1024;
inline constexpr int MIN_PASSWORD = 8;

inline constexpr int PAGE_ROLE = Qt::UserRole + 1;
inline constexpr int SESSION_ROLE = Qt::UserRole + 2;

// Sidebar entries that are not pages.
inline constexpr int LOG_OUT = -1;

// Sidebar rows with room at the sides, and the selection inset from the edges.
class InsetDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

QLabel* plain_label(const QString& text, QWidget* parent);
QLabel* muted_label(const QString& text, QWidget* parent);
QLabel* heading(const QString& text, QWidget* parent, double scale = 1.0);

// A section's caption, small and upper-case, like the sidebar's.
QLabel* caption(const QString& text, QWidget* parent);

// Muted, underlined text that acts on a click, with none of a button's chrome.
class LinkLabel : public QLabel {
    Q_OBJECT

public:
    LinkLabel(const QString& text, QWidget* parent);

signals:
    void clicked();

protected:
    void mouseReleaseEvent(QMouseEvent* event) override;
};

QFrame* rule(QWidget* parent);

// Each page scrolls on its own, with its title on top.
QWidget* titled_page(const QString& title, QWidget* content, QWidget* parent);

// A row of the account's details: what it is, its value, and buttons at the right.
QWidget* detail_row(const QString& name, QLabel* value, std::initializer_list<QPushButton*> buttons, QWidget* parent);

QString date_text(const QDateTime& time);

// A modal child of a window that can be destroyed while the child runs: the settings when signing out,
// a guild's windows when the guild goes away.
template <typename Dialog>
class Child {
public:
    explicit Child(Dialog* dialog)
        : dialog_ { dialog }
    {
    }

    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;

    ~Child()
    {
        delete dialog_.data();
    }

    Dialog* operator->() const
    {
        return dialog_.data();
    }

    Dialog* get() const
    {
        return dialog_.data();
    }

    // Empty when the child was destroyed while it ran; then its window is gone too.
    std::optional<int> exec()
    {
        int result = dialog_->exec();
        return dialog_ ? std::optional { result } : std::nullopt;
    }

private:
    QPointer<Dialog> dialog_;
};

// QMessageBox::question as a Child: empty when the parent was destroyed while it ran, and then the caller
// must not touch the parent.
std::optional<QMessageBox::StandardButton> ask(QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons, QMessageBox::StandardButton default_button);

} // namespace binguschat::ui
