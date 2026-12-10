// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "style.hpp"

#include <QHash>
#include <QMainWindow>
#include <QPointer>

class QAction;
class QKeyEvent;
class QStackedWidget;

class QQuickWidget;

namespace binguschat::ui {

class ClientPage;
class DebugWindow;
class GuildSettings;
class GuildStore;
class LoginPage;
class NotificationCenter;
class Notifier;
class SettingsDialog;
class PresenceStore;
class VoiceStore;

// The application window: the login page until an account is signed in, then the client. A menu
// bar holds the commands, a status bar the notices. The menu bar is hidden unless the user keeps it
// shown; tapping Alt shows it for a while, and Alt with a menu's letter opens that menu.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    // `notifier` shows desktop notifications; without one, the desktop's own.
    explicit MainWindow(Bridge& bridge, QWidget* parent = nullptr, Notifier* notifier = nullptr);
    ~MainWindow() override;

    [[nodiscard]] bool showing_login() const;

    // "Display name (@username)" while signed in; empty while signed out.
    [[nodiscard]] QString account_text() const;

    [[nodiscard]] ClientPage* client() const noexcept;

    // What shows the client page.
    [[nodiscard]] QWidget* client_view() const noexcept;
    [[nodiscard]] GuildStore& guilds() const noexcept;

    // The developer console, a window of its own; F12 shows and hides it.
    [[nodiscard]] DebugWindow* debug_window() const noexcept;

    // Opens the Join a Guild dialog.
    void join_guild();

    // Opens the settings, or brings them forward; null while signed out.
    void open_settings();
    void open_guild_settings(const QString& origin);

    // Asks first, then leaves the guild.
    void leave_guild(const QString& origin);
    [[nodiscard]] bool owns(const QString& origin) const;
    [[nodiscard]] SettingsDialog* settings() const;

    [[nodiscard]] NotificationCenter& notifications() const noexcept;

protected:
    // Coming back to the window reads the channel it shows.
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void build_menus();
    void show_login(const QString& message);
    void show_signed_in();
    void set_account(const AccountInfo& account);
    void apply_settings(const QHash<QString, QString>& settings);
    void apply_theme(ThemeMode mode);
    void sign_out();

    void set_menu_bar_kept(bool kept);
    void hide_menu_bar_unless_kept();
    [[nodiscard]] bool open_menu_by_mnemonic(const QKeyEvent* key);

    Bridge& bridge_;
    GuildStore* guilds_ = nullptr;
    VoiceStore* voice_ = nullptr;
    PresenceStore* presence_ = nullptr;
    QStackedWidget* pages_ = nullptr;

    // Shown until the core says whether an account is signed in, so the login page never flashes.
    QWidget* starting_ = nullptr;
    LoginPage* login_ = nullptr;
    ClientPage* client_ = nullptr;
    QQuickWidget* client_view_ = nullptr;
    DebugWindow* debug_ = nullptr;
    Notifier* notifier_ = nullptr;
    NotificationCenter* notifications_ = nullptr;

    AccountInfo account_;
    QPointer<SettingsDialog> settings_;
    QHash<QString, QPointer<GuildSettings>> guild_settings_;

    // The leave request awaiting its answer, or 0.
    quint64 leaving_ = 0;

    QString saved_tabs_;

    QAction* join_action_ = nullptr;
    QAction* settings_action_ = nullptr;
    QAction* sign_out_action_ = nullptr;
    QAction* refresh_action_ = nullptr;
    QAction* guild_settings_action_ = nullptr;
    QAction* leave_action_ = nullptr;
    QAction* member_list_action_ = nullptr;
    QAction* menu_bar_action_ = nullptr;

    // Alt went down with nothing else since.
    bool alt_tapped_ = false;
};

} // namespace binguschat::ui
