// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QDateTime>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QString>

#include <optional>

class QWidget;

namespace binguschat::ui {

// The ID server's limits (ID spec §2 and §10).
inline constexpr int MAX_DISPLAY_NAME = 64;
inline constexpr int MAX_BIO = 300;
inline constexpr qsizetype MAX_AVATAR_BYTES = 5 * 1024 * 1024;
inline constexpr int AVATAR_SIDE = 1024;
inline constexpr int MIN_PASSWORD = 8;

QLabel* plain_label(const QString& text, QWidget* parent);
QLabel* muted_label(const QString& text, QWidget* parent);

QString date_text(const QDateTime& time);

// A modal child of a window that can be destroyed while the child runs.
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
