// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "main_window.hpp"
#include "quick.hpp"

#include "bridge.hpp"
#include "client_page.hpp"
#include "debug_window.hpp"
#include "emoji_preferences.hpp"
#include "guild_rail.hpp"
#include "guild_settings.hpp"
#include "guild_store.hpp"
#include "join_dialog.hpp"
#include "login_page.hpp"
#include "notifications.hpp"
#include "presence_store.hpp"
#include "settings_dialog.hpp"
#include "style.hpp"
#include "voice_store.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QTimer>
#include <QMenuBar>
#include <QQmlError>
#include <QQuickWidget>
#include <QMessageBox>
#include <QRhiWidget>
#include <QStackedWidget>
#include <QStatusBar>
#include <QWindow>

#include <array>
#include <utility>

namespace binguschat::ui {

namespace {

    // Settings the window keeps through the core's settings store.
    const QString THEME_SETTING = QStringLiteral("ui.theme");
    const QString MEMBER_LIST_SETTING = QStringLiteral("ui.member_list");
    const QString TABS_SETTING = QStringLiteral("ui.tabs");
    const QString MENU_BAR_SETTING = QStringLiteral("ui.menu_bar");

    // How long notices stay in the status bar.
    constexpr int NOTICE_MS = 10'000;

} // namespace

MainWindow::MainWindow(Bridge& bridge, QWidget* parent, Notifier* notifier)
    : QMainWindow { parent }
    , bridge_ { bridge }
    , notifier_ { notifier }
{
    setWindowTitle(tr("Binguschat"));

    // Widgets are owned by their Qt parents, which delete them with the window.
    guilds_ = new GuildStore { bridge_, this };
    pages_ = new QStackedWidget { this };

    starting_ = new QWidget { pages_ };
    login_ = new LoginPage { bridge_, pages_ };
    voice_ = new VoiceStore { bridge_, this };
    presence_ = new PresenceStore { bridge_, this };
    client_ = new ClientPage { bridge_, *guilds_, *voice_, *presence_, *this,
        [this](QPointF point) { return client_view_->mapToGlobal(point.toPoint()); }, this };

    client_view_ = new QQuickWidget { &quick_engine(), pages_ };
    client_view_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    client_view_->setClearColor(theme_tokens().sidebar);
    client_view_->setFocusPolicy(Qt::StrongFocus);
    client_view_->setInitialProperties({ { QStringLiteral("page"), QVariant::fromValue(client_) } });
    client_view_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("ClientView"));

    for (const QQmlError& error : client_view_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    pages_->addWidget(starting_);
    pages_->addWidget(login_);
    pages_->addWidget(client_view_);
    setCentralWidget(pages_);
    resize(1100, 700);

    // Qt composes a window through QRhi when it holds such a widget, even a hidden one. Having it from
    // the start keeps the window from being recreated when the first video tile appears.
    auto* composition = new QRhiWidget { this };
    composition->hide();

    // A separate top-level window, deleted with this one.
    debug_ = new DebugWindow { bridge_, this };

    // Notifications, unless the user is looking at the channel already.
    if (notifier_ == nullptr) {
        notifier_ = make_desktop_notifier(this).release();
    }

    notifications_ = new NotificationCenter { bridge_, *guilds_, *client_->avatars(), *notifier_, this };
    client_->set_notifications(notifications_);

    connect(presence_, &PresenceStore::changed, this, [this] {
        notifications_->set_do_not_disturb(presence_->chosen() == core::PresenceStatus::DO_NOT_DISTURB);
    });

    notifications_->set_visible_check([this](const QString& origin, const QString& channel_id) {
        return isActiveWindow() && !isMinimized() && pages_->currentWidget() == client_view_ && client_->current_origin() == origin
            && client_->current_channel() == channel_id;
    });

    connect(notifications_, &NotificationCenter::open_channel, this, [this](const QString& origin, const QString& channel_id) {
        if (isMinimized()) {
            showNormal();
        }

        raise();
        activateWindow();
        client_->show_channel(origin, channel_id);
    });

    connect(notifications_, &NotificationCenter::notified, this, [this] { QApplication::alert(this); });
    connect(client_, &ClientPage::channel_shown, notifications_, &NotificationCenter::channel_read);

    build_menus();
    statusBar()->setSizeGripEnabled(true);

    set_menu_bar_kept(false);
    qApp->installEventFilter(this);

    // The account comes before restored and signed_in, so the client shows it from the start.
    connect(&bridge_, &Bridge::account_changed, this, &MainWindow::set_account);

    connect(&bridge_, &Bridge::restored, this, [this](bool signed_in, const QString&, const QString&) {
        if (signed_in) {
            show_signed_in();
        } else {
            show_login({ });
        }
    });

    connect(&bridge_, &Bridge::settings_restored, this, &MainWindow::apply_settings);

    connect(&EmojiPreferences::instance(), &EmojiPreferences::setting_changed, this,
        [this](const QString& key, const QString& value) { bridge_.save_setting(key, value); });

    connect(&bridge_, &Bridge::signed_in, this, &MainWindow::show_signed_in);
    connect(&bridge_, &Bridge::signed_out, this, &MainWindow::show_login);

    connect(&bridge_, &Bridge::storage_failed, this, [this](const QString& message) {
        statusBar()->showMessage(tr("Could not save: %1").arg(message), NOTICE_MS);
    });

    // Without a reason the user left on purpose (signing out), and needs no notice.
    connect(guilds_, &GuildStore::guild_removed, this, [this](const QString& origin, const QString& reason) {
        if (QPointer<GuildSettings> window = guild_settings_.take(origin)) {
            window->close();
        }

        if (!reason.isEmpty()) {
            statusBar()->showMessage(tr("Left %1: %2").arg(origin, reason), NOTICE_MS);
        }
    });

    connect(client_, &ClientPage::tabs_changed, this, [this] {
        refresh_action_->setEnabled(!client_->current_origin().isEmpty());
        guild_settings_action_->setEnabled(!client_->current_origin().isEmpty());
        leave_action_->setEnabled(!client_->current_origin().isEmpty());

        if (QString tabs = client_->saved_tabs(); tabs != saved_tabs_) {
            saved_tabs_ = tabs;
            bridge_.save_setting(TABS_SETTING, tabs);
        }
    });

    connect(client_, &ClientPage::join_requested, this, &MainWindow::join_guild);
    connect(client_, &ClientPage::settings_requested, this, &MainWindow::open_settings);
    connect(client_, &ClientPage::guild_settings_requested, this, &MainWindow::open_guild_settings);
    connect(client_, &ClientPage::leave_requested, this, &MainWindow::leave_guild);

    connect(&bridge_, &Bridge::guild_left, this, [this](quint64 request) {
        if (request == leaving_) {
            leaving_ = 0;
        }
    });

    connect(&bridge_, &Bridge::guild_leave_failed, this, [this](quint64 request, const QString&, const QString& message) {
        if (request == leaving_) {
            leaving_ = 0;
            statusBar()->showMessage(tr("Could not leave the guild: %1").arg(message), NOTICE_MS);
        }
    });

    // The header's button and the View menu stay in step; the action saves the setting.
    connect(client_, &ClientPage::member_list_toggled, this, [this](bool shown) { member_list_action_->setChecked(shown); });

    connect(client_, &ClientPage::status_message, this, [this](const QString& message) {
        statusBar()->showMessage(message, NOTICE_MS);
    });

    connect(client_, &ClientPage::title_changed, this, [this](const QString& title) {
        setWindowTitle(title.isEmpty() ? tr("Binguschat") : tr("%1 — Binguschat").arg(title));
    });
}

bool MainWindow::showing_login() const
{
    return pages_->currentWidget() == login_;
}

QString MainWindow::account_text() const
{
    if (pages_->currentWidget() != client_view_) {
        return { };
    }

    return QStringLiteral("%1 (@%2)").arg(account_.name(), account_.username);
}

ClientPage* MainWindow::client() const noexcept
{
    return client_;
}

GuildStore& MainWindow::guilds() const noexcept
{
    return *guilds_;
}

QWidget* MainWindow::client_view() const noexcept
{
    return client_view_;
}

MainWindow::~MainWindow()
{
    // The view lets go of the page before the page goes.
    delete client_view_;
}

DebugWindow* MainWindow::debug_window() const noexcept
{
    return debug_;
}

void MainWindow::join_guild()
{
    auto* dialog = new JoinDialog { bridge_, this };

    connect(dialog, &JoinDialog::joined, this, [this](const QString& origin) {
        client_->select_guild(origin);
        statusBar()->showMessage(tr("Joined %1.").arg(origin), NOTICE_MS);
    });

    dialog->open();
}

void MainWindow::build_menus()
{
    QMenu* file = menuBar()->addMenu(tr("&File"));

    join_action_ = file->addAction(tr("&Join Guild…"), this, &MainWindow::join_guild);
    join_action_->setShortcut(QKeySequence { Qt::CTRL | Qt::Key_J });
    join_action_->setEnabled(false);

    file->addSeparator();

    QAction* new_tab = file->addAction(tr("New &Tab"), client_, &ClientPage::new_tab);
    new_tab->setShortcut(QKeySequence { Qt::CTRL | Qt::Key_T });

    QAction* close_tab = file->addAction(tr("&Close Tab"), client_, &ClientPage::close_current_tab);
    close_tab->setShortcut(QKeySequence { Qt::CTRL | Qt::Key_W });

    file->addSeparator();

    settings_action_ = file->addAction(tr("&Settings…"), this, &MainWindow::open_settings);
    settings_action_->setShortcut(QKeySequence { Qt::CTRL | Qt::Key_Comma });
    settings_action_->setMenuRole(QAction::PreferencesRole);
    settings_action_->setEnabled(false);

    sign_out_action_ = file->addAction(tr("&Log Out…"), this, &MainWindow::sign_out);
    sign_out_action_->setEnabled(false);

    file->addSeparator();
    QAction* quit = file->addAction(tr("&Quit"), qApp, &QApplication::quit);
    quit->setShortcut(QKeySequence::Quit);
    quit->setMenuRole(QAction::QuitRole);

    QMenu* view = menuBar()->addMenu(tr("&View"));

    member_list_action_ = view->addAction(tr("&Member List"));
    member_list_action_->setCheckable(true);
    member_list_action_->setChecked(true);
    member_list_action_->setShortcut(QKeySequence { Qt::CTRL | Qt::Key_U });

    connect(member_list_action_, &QAction::toggled, this, [this](bool shown) {
        client_->set_member_list_shown(shown);
        bridge_.save_setting(MEMBER_LIST_SETTING, shown ? QStringLiteral("shown") : QStringLiteral("hidden"));
    });

    menu_bar_action_ = view->addAction(tr("Menu &Bar"));
    menu_bar_action_->setCheckable(true);

    connect(menu_bar_action_, &QAction::toggled, this, [this](bool kept) {
        set_menu_bar_kept(kept);
        bridge_.save_setting(MENU_BAR_SETTING, kept ? QStringLiteral("shown") : QStringLiteral("hidden"));
    });

    QMenu* theme = view->addMenu(tr("&Theme"));
    auto* themes = new QActionGroup { this };

    const std::array<std::pair<QString, ThemeMode>, 3> modes = { {
        { tr("&System"), ThemeMode::SYSTEM },
        { tr("&Light"), ThemeMode::LIGHT },
        { tr("&Dark"), ThemeMode::DARK },
    } };

    for (const auto& [label, mode] : modes) {
        QAction* action = theme->addAction(label);
        action->setCheckable(true);
        action->setChecked(theme_mode() == mode);
        action->setData(static_cast<int>(mode));
        themes->addAction(action);

        connect(action, &QAction::triggered, this, [this, mode] { apply_theme(mode); });
    }

    view->addSeparator();

    // Works from the debug window too, so it can close itself.
    QAction* debug = view->addAction(tr("&Debug Console"), debug_, &DebugWindow::toggle);
    debug->setShortcut(QKeySequence { Qt::Key_F12 });
    debug->setShortcutContext(Qt::ApplicationShortcut);

    QMenu* guild = menuBar()->addMenu(tr("&Guild"));

    refresh_action_ = guild->addAction(tr("&Refresh"), this, [this] {
        if (!client_->current_origin().isEmpty()) {
            bridge_.refresh_guild(client_->current_origin());
        }
    });
    refresh_action_->setShortcut(QKeySequence::Refresh);
    refresh_action_->setEnabled(false);

    guild_settings_action_ = guild->addAction(tr("Guild &Settings…"), this, [this] {
        if (!client_->current_origin().isEmpty()) {
            open_guild_settings(client_->current_origin());
        }
    });
    guild_settings_action_->setEnabled(false);

    leave_action_ = guild->addAction(tr("&Leave Guild…"), this, [this] {
        if (!client_->current_origin().isEmpty()) {
            leave_guild(client_->current_origin());
        }
    });
    leave_action_->setEnabled(false);

    // The guild always refuses its owner leaving.
    connect(guild, &QMenu::aboutToShow, this, [this] { leave_action_->setVisible(!owns(client_->current_origin())); });

    QMenu* help = menuBar()->addMenu(tr("&Help"));
    QAction* about = help->addAction(tr("&About Binguschat"), this, [this] {
        QMessageBox::about(this, tr("About Binguschat"), tr("Binguschat %1\nA federated chat client.").arg(QApplication::applicationVersion()));
    });
    about->setMenuRole(QAction::AboutRole);

    // Shortcuts of actions only in a hidden menu bar do nothing; the window holds them too.
    for (QAction* action : menuBar()->findChildren<QAction*>()) {
        if (!action->shortcut().isEmpty()) {
            addAction(action);
        }
    }

    // Shown for a menu, the bar goes again once no menu is open.
    for (QMenu* menu : menuBar()->findChildren<QMenu*>()) {
        connect(menu, &QMenu::aboutToHide, this, [this] {
            QTimer::singleShot(0, this, [this] {
                if (QApplication::activePopupWidget() == nullptr) {
                    hide_menu_bar_unless_kept();
                }
            });
        });
    }
}

void MainWindow::set_menu_bar_kept(bool kept)
{
    menuBar()->setVisible(kept || menuBar()->isNativeMenuBar());
}

void MainWindow::hide_menu_bar_unless_kept()
{
    if (!menu_bar_action_->isChecked()) {
        set_menu_bar_kept(false);
    }
}

bool MainWindow::open_menu_by_mnemonic(const QKeyEvent* key)
{
    QKeySequence pressed { Qt::ALT | static_cast<Qt::Key>(key->key()) };

    for (QAction* action : menuBar()->actions()) {
        if (action->isVisible() && QKeySequence::mnemonic(action->text()) == pressed) {
            menuBar()->show();
            menuBar()->setActiveAction(action);
            return true;
        }
    }

    return false;
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (menu_bar_action_->isChecked() || menuBar()->isNativeMenuBar()) {
        return QMainWindow::eventFilter(watched, event);
    }

    // Keys reach the window once, then each widget they pass through.
    if (watched == windowHandle() && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);

        if (key->key() == Qt::Key_Alt) {
            alt_tapped_ = !key->isAutoRepeat() && (key->modifiers() & ~Qt::AltModifier) == Qt::NoModifier;
            return QMainWindow::eventFilter(watched, event);
        }

        alt_tapped_ = false;

        if (key->key() == Qt::Key_Escape && menuBar()->isVisible()) {
            hide_menu_bar_unless_kept();
        } else if (key->modifiers() == Qt::AltModifier && !menuBar()->isVisible() && open_menu_by_mnemonic(key)) {
            return true;
        }
    } else if (watched == windowHandle() && event->type() == QEvent::KeyRelease) {
        auto* key = static_cast<QKeyEvent*>(event);

        if (key->key() == Qt::Key_Alt && !key->isAutoRepeat() && std::exchange(alt_tapped_, false)) {
            menuBar()->setVisible(!menuBar()->isVisible());
        }
    } else if (auto* widget = qobject_cast<QWidget*>(watched); widget != nullptr && widget->window() == this) {
        // A shortcut with Alt (Alt+Left) is not a tap.
        if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(event)->key() != Qt::Key_Alt) {
            alt_tapped_ = false;
        }

        if (event->type() == QEvent::MouseButtonPress) {
            alt_tapped_ = false;

            if (menuBar()->isVisible() && widget != menuBar() && !menuBar()->isAncestorOf(widget)) {
                hide_menu_bar_unless_kept();
            }
        }
    }

    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::show_login(const QString& message)
{
    // Whatever the settings were doing ended with the session.
    if (settings_) {
        settings_->close();
    }

    for (const QPointer<GuildSettings>& window : std::as_const(guild_settings_)) {
        if (window) {
            window->close();
        }
    }

    guild_settings_.clear();

    account_ = { };
    join_action_->setEnabled(false);
    settings_action_->setEnabled(false);
    sign_out_action_->setEnabled(false);
    login_->show_message(message);
    pages_->setCurrentWidget(login_);
    login_->setFocus();
}

void MainWindow::show_signed_in()
{
    join_action_->setEnabled(true);
    settings_action_->setEnabled(true);
    sign_out_action_->setEnabled(true);
    pages_->setCurrentWidget(client_view_);
    client_->focus_composer();
}

void MainWindow::set_account(const AccountInfo& account)
{
    account_ = account;
    client_->set_account(account);

    if (settings_) {
        settings_->set_account(account);
    }
}

void MainWindow::open_settings()
{
    if (pages_->currentWidget() != client_view_) {
        return;
    }

    if (settings_) {
        settings_->raise();
        settings_->activate();
        return;
    }

    auto* dialog = new SettingsDialog { bridge_, *voice_, account_, theme_mode(), member_list_action_->isChecked(), notifications_, this };

    connect(dialog, &SettingsDialog::theme_chosen, this, &MainWindow::apply_theme);
    connect(dialog, &SettingsDialog::member_list_chosen, member_list_action_, &QAction::setChecked);

    settings_ = dialog;
    dialog->open();
}

void MainWindow::open_guild_settings(const QString& origin)
{
    if (pages_->currentWidget() != client_view_ || guilds_->find(origin) == nullptr || client_->avatars() == nullptr) {
        return;
    }

    if (QPointer<GuildSettings> open = guild_settings_.value(origin)) {
        open->raise();
        return;
    }

    auto* window = new GuildSettings { bridge_, *guilds_, *client_->avatars(), [this] { return account_.avatar_file; }, origin, this };
    guild_settings_.insert(origin, window);
    window->open();
}

bool MainWindow::owns(const QString& origin) const
{
    const GuildEntry* guild = guilds_->find(origin);
    return guild != nullptr && guild->state && guild->state->self.is_owner;
}

void MainWindow::leave_guild(const QString& origin)
{
    const GuildEntry* guild = guilds_->find(origin);

    if (guild == nullptr || leaving_ != 0 || owns(origin)) {
        return;
    }

    QString name = guild->name();
    auto answer = QMessageBox::question(this, tr("Leave Guild"),
        tr("Leave %1? You will need to join again, and an invite if the guild requires one.").arg(name),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);

    if (answer != QMessageBox::Yes) {
        return;
    }

    leaving_ = bridge_.leave_guild(origin);
    statusBar()->showMessage(tr("Leaving %1…").arg(name), NOTICE_MS);
}

SettingsDialog* MainWindow::settings() const
{
    return settings_;
}

NotificationCenter& MainWindow::notifications() const noexcept
{
    return *notifications_;
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);

    if (event->type() == QEvent::ActivationChange && !isActiveWindow() && QApplication::activePopupWidget() == nullptr) {
        hide_menu_bar_unless_kept();
    }

    if (event->type() == QEvent::ActivationChange && isActiveWindow() && pages_->currentWidget() == client_view_) {
        bridge_.refresh_account();

        if (!client_->current_channel().isEmpty()) {
            notifications_->channel_read(client_->current_origin(), client_->current_channel());
        }
    }
}

void MainWindow::sign_out()
{
    if (ask_to_sign_out(this)) {
        bridge_.sign_out();
    }
}

void MainWindow::apply_theme(ThemeMode mode)
{
    set_theme_mode(mode);

    for (QAction* action : menuBar()->findChildren<QAction*>()) {
        if (action->isCheckable() && action->data().isValid() && action->data().toInt() == static_cast<int>(mode)) {
            action->setChecked(true);
        }
    }

    bridge_.save_setting(THEME_SETTING, mode == ThemeMode::LIGHT ? QStringLiteral("light")
            : mode == ThemeMode::DARK                            ? QStringLiteral("dark")
                                                                 : QStringLiteral("system"));
}

void MainWindow::apply_settings(const QHash<QString, QString>& settings)
{
    QString theme = settings.value(THEME_SETTING);
    ThemeMode mode = theme == QStringLiteral("light") ? ThemeMode::LIGHT : theme == QStringLiteral("dark") ? ThemeMode::DARK : ThemeMode::SYSTEM;
    set_theme_mode(mode);

    for (QAction* action : menuBar()->findChildren<QAction*>()) {
        if (action->isCheckable() && action->data().isValid() && action->data().toInt() == static_cast<int>(mode)) {
            action->setChecked(true);
        }
    }

    QSignalBlocker menu_bar_blocker { menu_bar_action_ };
    menu_bar_action_->setChecked(settings.value(MENU_BAR_SETTING) == QStringLiteral("shown"));
    set_menu_bar_kept(menu_bar_action_->isChecked());

    bool members = settings.value(MEMBER_LIST_SETTING) != QStringLiteral("hidden");
    QSignalBlocker blocker { member_list_action_ };
    member_list_action_->setChecked(members);
    client_->set_member_list_shown(members);

    saved_tabs_ = settings.value(TABS_SETTING);
    client_->restore_tabs(saved_tabs_);
    notifications_->apply_settings(settings);
    EmojiPreferences::instance().restore(settings);
}

} // namespace binguschat::ui
