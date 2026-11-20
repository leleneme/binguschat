// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QWidget>

class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

namespace binguschat::ui {

class Bridge;

// Signing in to an ID server: email or username, and password. The ID server is the build's default
// (BINGUSCHAT_DEFAULT_ID_SERVER) unless changed under Advanced.
class LoginPage : public QWidget {
    Q_OBJECT

public:
    explicit LoginPage(Bridge& bridge, QWidget* parent = nullptr);

    // Shows a message above the form, such as why the user was signed out.
    void show_message(const QString& message);

    [[nodiscard]] QString message() const;

    // The ID server a sign-in would use now.
    [[nodiscard]] QString issuer() const;

private:
    void submit();
    void set_busy(bool busy);
    void update_submit();

    Bridge& bridge_;

    // The sign-in in flight; 0 when none is.
    quint64 request_ = 0;

    QLineEdit* login_ = nullptr;
    QLineEdit* password_ = nullptr;
    QFormLayout* fields_ = nullptr;
    QToolButton* advanced_ = nullptr;
    QLineEdit* issuer_ = nullptr;
    QPushButton* submit_ = nullptr;
    QLabel* message_ = nullptr;
};

} // namespace binguschat::ui
