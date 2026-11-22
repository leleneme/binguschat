// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QDialog>

class QDialogButtonBox;
class QLabel;
class QLineEdit;

namespace binguschat::ui {

class Bridge;

// Joining a guild: its address, and an invite code when the guild needs one. If the guild says its
// address is another one, the user is asked before continuing there. Closes itself once joined.
class JoinDialog : public QDialog {
    Q_OBJECT

public:
    explicit JoinDialog(Bridge& bridge, QWidget* parent = nullptr);

    [[nodiscard]] QString message() const;

    // The origin joined; empty until then.
    [[nodiscard]] QString joined_origin() const;

signals:
    // Asked when a guild names another address; the answer goes back to the core. Tests replace
    // the question by connecting here and setting `accept`.
    void confirm_origin_change(const QString& from, const QString& to, bool& accept);

private:
    void submit();
    void set_busy(bool busy);
    void show_message(const QString& text);
    void update_submit();
    void ask_origin_change(quint64 request, const QString& from, const QString& to);

    Bridge& bridge_;
    quint64 request_ = 0;
    QString joined_;

    QLineEdit* address_ = nullptr;
    QLineEdit* invite_ = nullptr;
    QLabel* message_ = nullptr;
    QDialogButtonBox* buttons_ = nullptr;
};

} // namespace binguschat::ui
