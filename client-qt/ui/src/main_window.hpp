// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QMainWindow>

class QLabel;
class QStackedWidget;

namespace binguschat::ui {

class Bridge;
class DebugWindow;
class LoginPage;

// The application window: the login page until an account is signed in, then the client itself
// (for now a placeholder naming the account).
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(Bridge& bridge, QWidget* parent = nullptr);

    [[nodiscard]] bool showing_login() const;

    // Who the signed-in page names; empty while signed out.
    [[nodiscard]] QString account_text() const;

    // The developer console, a window of its own; F12 shows and hides it.
    [[nodiscard]] DebugWindow* debug_window() const noexcept;

private:
    void show_login(const QString& message);
    void show_signed_in(const QString& username, const QString& display_name);
    void set_account(const QString& username, const QString& display_name);

    Bridge& bridge_;
    QStackedWidget* pages_ = nullptr;

    // Shown until the core says whether an account is signed in, so the login page never flashes.
    QWidget* starting_ = nullptr;
    LoginPage* login_ = nullptr;
    QWidget* signed_in_ = nullptr;
    QLabel* account_ = nullptr;
    DebugWindow* debug_ = nullptr;
};

} // namespace binguschat::ui
