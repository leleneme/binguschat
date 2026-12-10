// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "style.hpp"

#include <QHash>
#include <QPointer>
#include <QQuickView>
#include <QTimer>
#include <QtQmlIntegration>

namespace binguschat::ui {

class ClientPage;
class DebugWindow;
class GuildSettings;
class GuildStore;
class LoginForm;
class NotificationCenter;
class Popups;
class Notifier;
class SettingsDialog;
class PresenceStore;
class VoiceStore;

// The application window, for its QML (MainView.qml): the login page until an account is signed in,
// then the client. A menu bar holds the commands, a status line the notices. The menu bar is hidden
// unless the user keeps it shown; tapping Alt shows it for a while, and Alt with a menu's letter
// opens that menu.
class MainWindow : public QQuickView {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the application")
    Q_MOC_INCLUDE("client_page.hpp")
    Q_MOC_INCLUDE("login_page.hpp")
    Q_MOC_INCLUDE("context_menu.hpp")

    // "starting" until the core says whether an account is signed in, then "login" or "client".
    Q_PROPERTY(QString page READ page NOTIFY page_changed)
    Q_PROPERTY(binguschat::ui::ClientPage* client READ client CONSTANT)
    Q_PROPERTY(binguschat::ui::LoginForm* login READ login_form CONSTANT)

    // The guild shown, and whether the user owns it (the guild refuses its owner leaving).
    Q_PROPERTY(bool has_guild READ has_guild NOTIFY guild_changed)
    Q_PROPERTY(bool owns_guild READ owns_guild NOTIFY guild_changed)

    Q_PROPERTY(bool member_list READ member_list WRITE set_member_list NOTIFY member_list_changed)
    Q_PROPERTY(bool menu_bar_kept READ menu_bar_kept WRITE set_menu_bar_kept NOTIFY menu_bar_changed)
    Q_PROPERTY(bool menu_bar_shown READ menu_bar_shown NOTIFY menu_bar_changed)

    // "system", "light" or "dark".
    Q_PROPERTY(QString theme READ theme WRITE set_theme NOTIFY theme_changed)

    // The last notice, until it times out.
    Q_PROPERTY(QString status READ status NOTIFY status_changed)

    Q_PROPERTY(QString version READ version CONSTANT)

    // Where the controllers' menus and questions come from.
    Q_PROPERTY(binguschat::ui::Popups* popups READ popups CONSTANT)

    // What logging out does, to ask first.
    Q_PROPERTY(QString sign_out_question READ sign_out_question CONSTANT)

public:
    // `notifier` shows desktop notifications; without one, the desktop's own.
    explicit MainWindow(Bridge& bridge, Notifier* notifier = nullptr);
    ~MainWindow() override;

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;
    MainWindow(MainWindow&&) = delete;
    MainWindow& operator=(MainWindow&&) = delete;

    [[nodiscard]] QString page() const { return page_; }
    [[nodiscard]] bool showing_login() const;

    // "Display name (@username)" while signed in; empty while signed out.
    [[nodiscard]] QString account_text() const;

    [[nodiscard]] ClientPage* client() const noexcept;
    [[nodiscard]] LoginForm* login_form() const noexcept;
    [[nodiscard]] GuildStore& guilds() const noexcept;

    // The developer console, a window of its own; F12 shows and hides it.
    [[nodiscard]] DebugWindow* debug_window() const noexcept;

    [[nodiscard]] bool has_guild() const;
    [[nodiscard]] bool owns_guild() const;
    [[nodiscard]] bool owns(const QString& origin) const;
    [[nodiscard]] bool member_list() const noexcept { return member_list_; }
    void set_member_list(bool shown);
    [[nodiscard]] bool menu_bar_kept() const noexcept { return menu_bar_kept_; }
    void set_menu_bar_kept(bool kept);
    [[nodiscard]] bool menu_bar_shown() const noexcept { return menu_bar_kept_ || menu_bar_shown_; }
    [[nodiscard]] QString theme() const;
    void set_theme(const QString& theme);
    [[nodiscard]] QString status() const { return status_; }
    [[nodiscard]] static QString version();
    [[nodiscard]] static Popups* popups();
    [[nodiscard]] static QString sign_out_question();

    // Opens the Join a Guild dialog.
    Q_INVOKABLE void join_guild();

    // Opens the settings, or brings them forward; nothing while signed out.
    Q_INVOKABLE void open_settings();
    Q_INVOKABLE void open_guild_settings(const QString& origin);
    Q_INVOKABLE void open_current_guild_settings();
    Q_INVOKABLE void refresh_guild();
    Q_INVOKABLE void toggle_debug();
    Q_INVOKABLE void quit();

    // Asks first (leave_asked), then leaves the guild once `leave` comes back.
    void leave_guild(const QString& origin);
    Q_INVOKABLE void leave_current_guild();
    Q_INVOKABLE void leave(const QString& origin);

    // The user said yes to logging out.
    Q_INVOKABLE void sign_out();

    // A key sequence as the user reads it on this system.
    Q_INVOKABLE static QString keys(const QVariant& sequence);

    Q_INVOKABLE void hide_menu_bar_unless_kept();

    [[nodiscard]] SettingsDialog* settings() const;
    [[nodiscard]] NotificationCenter& notifications() const noexcept;

signals:
    void page_changed();
    void guild_changed();
    void member_list_changed();
    void menu_bar_changed();
    void theme_changed();
    void status_changed();

    // Leaving `origin` waits for the user's yes.
    void leave_asked(const QString& origin, const QString& name);

protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void set_page(const QString& page);
    void show_login(const QString& message);
    void show_signed_in();
    void set_account(const AccountInfo& account);
    void apply_settings(const QHash<QString, QString>& settings);
    void apply_theme(ThemeMode mode);
    void show_status(const QString& message);
    void activation_changed();
    [[nodiscard]] bool open_menu_by_mnemonic(int key);

    Bridge& bridge_;
    GuildStore* guilds_ = nullptr;
    VoiceStore* voice_ = nullptr;
    PresenceStore* presence_ = nullptr;
    LoginForm* login_ = nullptr;
    ClientPage* client_ = nullptr;
    DebugWindow* debug_ = nullptr;
    Notifier* notifier_ = nullptr;
    NotificationCenter* notifications_ = nullptr;

    QString page_ = QStringLiteral("starting");
    AccountInfo account_;
    QPointer<SettingsDialog> settings_;
    QHash<QString, QPointer<GuildSettings>> guild_settings_;

    // The leave request awaiting its answer, or 0.
    quint64 leaving_ = 0;

    QString saved_tabs_;
    bool member_list_ = true;
    bool menu_bar_kept_ = false;

    // Shown for a while by Alt or a menu's letter.
    bool menu_bar_shown_ = false;

    QString status_;
    QTimer status_timer_;

    // Alt went down with nothing else since.
    bool alt_tapped_ = false;
};

} // namespace binguschat::ui
