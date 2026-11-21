// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QMainWindow>

class QAction;
class QStackedWidget;

namespace binguschat::ui {

class Bridge;
class ClientPage;
class DebugWindow;
class GuildStore;
class LoginPage;

// The application window: the login page until an account is signed in, then the client. A menu
// bar holds the commands, a status bar the notices.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(Bridge& bridge, QWidget* parent = nullptr);

    [[nodiscard]] bool showing_login() const;

    // "Display name (@username)" while signed in; empty while signed out.
    [[nodiscard]] QString account_text() const;

    [[nodiscard]] ClientPage* client() const noexcept;
    [[nodiscard]] GuildStore& guilds() const noexcept;

    // The developer console, a window of its own; F12 shows and hides it.
    [[nodiscard]] DebugWindow* debug_window() const noexcept;

    // Opens the Join a Guild dialog.
    void join_guild();

private:
    void build_menus();
    void show_login(const QString& message);
    void show_signed_in(const QString& username, const QString& display_name);
    void set_account(const QString& username, const QString& display_name);
    void apply_settings(const QHash<QString, QString>& settings);

    Bridge& bridge_;
    GuildStore* guilds_ = nullptr;
    QStackedWidget* pages_ = nullptr;

    // Shown until the core says whether an account is signed in, so the login page never flashes.
    QWidget* starting_ = nullptr;
    LoginPage* login_ = nullptr;
    ClientPage* client_ = nullptr;
    DebugWindow* debug_ = nullptr;

    QString username_;
    QString display_name_;

    // The guild to select once it appears, from the saved settings.
    QString saved_guild_;

    QAction* join_action_ = nullptr;
    QAction* refresh_action_ = nullptr;
    QAction* member_list_action_ = nullptr;
};

} // namespace binguschat::ui
