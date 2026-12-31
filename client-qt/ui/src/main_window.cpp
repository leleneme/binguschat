// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "main_window.hpp"
#include "quick.hpp"

#include "bridge.hpp"
#include "client_page.hpp"
#include "context_menu.hpp"
#include "debug_window.hpp"
#include "emoji_preferences.hpp"
#include "linked_images.hpp"
#include "saved_gifs.hpp"
#include "guild_settings.hpp"
#include "guild_store.hpp"
#include "join_dialog.hpp"
#include "login_page.hpp"
#include "notifications.hpp"
#include "presence_store.hpp"
#include "settings_dialog.hpp"
#include "style.hpp"
#include "voice_store.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QQmlError>
#include <QQuickItem>

#include <utility>

namespace binguschat::ui {

namespace {

    const QString THEME_SETTING = QStringLiteral("ui.theme");
    const QString MEMBER_LIST_SETTING = QStringLiteral("ui.member_list");
    const QString TABS_SETTING = QStringLiteral("ui.tabs");
    const QString MENU_BAR_SETTING = QStringLiteral("ui.menu_bar");

    constexpr int NOTICE_MS = 10'000;

    QString theme_name(ThemeMode mode)
    {
        switch (mode) {
        case ThemeMode::LIGHT:
            return QStringLiteral("light");
        case ThemeMode::DARK:
            return QStringLiteral("dark");
        case ThemeMode::SYSTEM:
            break;
        }

        return QStringLiteral("system");
    }

    ThemeMode theme_mode_named(const QString& name)
    {
        if (name == QStringLiteral("light")) {
            return ThemeMode::LIGHT;
        }

        return name == QStringLiteral("dark") ? ThemeMode::DARK : ThemeMode::SYSTEM;
    }

} // namespace

MainWindow::MainWindow(Bridge& bridge, Notifier* notifier)
    : QQuickView { &quick_engine(), nullptr }
    , bridge_ { bridge }
    , notifier_ { notifier }
{
    setTitle(qtTrId("menu.app_name"));
    setResizeMode(QQuickView::SizeRootObjectToView);
    setColor(theme_tokens().sidebar);
    resize(1100, 700);

    guilds_ = new GuildStore { bridge_, this };
    login_ = new LoginForm { bridge_, this };
    voice_ = new VoiceStore { bridge_, this };
    presence_ = new PresenceStore { bridge_, this };
    client_ = new ClientPage { bridge_, *guilds_, *voice_, *presence_, *this,
        [this](QPointF point) { return mapToGlobal(point.toPoint()); }, this };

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
        return isActive() && visibility() != QWindow::Minimized && page_ == QStringLiteral("client") && client_->current_origin() == origin
            && client_->current_channel() == channel_id;
    });

    connect(notifications_, &NotificationCenter::open_channel, this, [this](const QString& origin, const QString& channel_id) {
        if (visibility() == QWindow::Minimized) {
            showNormal();
        }

        raise();
        requestActivate();
        client_->show_channel(origin, channel_id);
    });

    connect(notifications_, &NotificationCenter::notified, this, [this] { alert(0); });
    connect(client_, &ClientPage::channel_shown, notifications_, &NotificationCenter::channel_read);

    status_timer_.setSingleShot(true);
    status_timer_.setInterval(NOTICE_MS);

    connect(&status_timer_, &QTimer::timeout, this, [this] {
        status_.clear();
        emit status_changed();
    });

    connect(this, &QWindow::activeChanged, this, &MainWindow::activation_changed);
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

    SavedGifs::instance().set_directory(bridge_.saved_gifs_directory());
    connect(&SavedGifs::instance(), &SavedGifs::failed, this, [this](const QString& message) { show_status(qtTrId("menu.could_not_save_gif").arg(message)); });

    connect(&SavedGifs::instance(), &SavedGifs::setting_changed, this,
        [this](const QString& key, const QString& value) { bridge_.save_setting(key, value); });

    connect(&LinkedImagePreference::instance(), &LinkedImagePreference::setting_changed, this,
        [this](const QString& key, const QString& value) { bridge_.save_setting(key, value); });

    connect(&bridge_, &Bridge::signed_in, this, &MainWindow::show_signed_in);
    connect(&bridge_, &Bridge::signed_out, this, &MainWindow::show_login);

    connect(&bridge_, &Bridge::storage_failed, this, [this](const QString& message) { show_status(qtTrId("menu.could_not_save").arg(message)); });

    // Without a reason the user left on purpose (signing out), and needs no notice.
    connect(guilds_, &GuildStore::guild_removed, this, [this](const QString& origin, const QString& reason) {
        if (QPointer<GuildSettings> window = guild_settings_.take(origin)) {
            window->close();
        }

        if (!reason.isEmpty()) {
            show_status(qtTrId("menu.left").arg(origin, reason));
        }
    });

    connect(guilds_, &GuildStore::guild_changed, this, [this] { emit guild_changed(); });

    connect(client_, &ClientPage::tabs_changed, this, [this] {
        emit guild_changed();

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
            show_status(qtTrId("menu.could_not_leave_guild").arg(message));
        }
    });

    // The header's button and the View menu stay in step; the setting is saved either way.
    connect(client_, &ClientPage::member_list_toggled, this, &MainWindow::set_member_list);
    connect(client_, &ClientPage::status_message, this, &MainWindow::show_status);

    connect(client_, &ClientPage::title_changed, this, [this](const QString& title) {
        setTitle(title.isEmpty() ? qtTrId("menu.app_name") : qtTrId("menu.window_title").arg(title));
    });

    setInitialProperties({ { QStringLiteral("app"), QVariant::fromValue(this) } });
    loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("MainView"));

    for (const QQmlError& error : errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }
}

// The scene lets go of the pages before they go.
MainWindow::~MainWindow()
{
    qApp->removeEventFilter(this);
    setSource({ });
}

bool MainWindow::showing_login() const
{
    return page_ == QStringLiteral("login");
}

QString MainWindow::account_text() const
{
    if (page_ != QStringLiteral("client")) {
        return { };
    }

    return QStringLiteral("%1 (@%2)").arg(account_.name(), account_.username);
}

ClientPage* MainWindow::client() const noexcept
{
    return client_;
}

LoginForm* MainWindow::login_form() const noexcept
{
    return login_;
}

GuildStore& MainWindow::guilds() const noexcept
{
    return *guilds_;
}

DebugWindow* MainWindow::debug_window() const noexcept
{
    return debug_;
}

bool MainWindow::has_guild() const
{
    return !client_->current_origin().isEmpty();
}

bool MainWindow::owns_guild() const
{
    return owns(client_->current_origin());
}

bool MainWindow::owns(const QString& origin) const
{
    const GuildEntry* guild = guilds_->find(origin);
    return guild != nullptr && guild->state && guild->state->self.is_owner;
}

void MainWindow::set_member_list(bool shown)
{
    if (shown == member_list_) {
        return;
    }

    member_list_ = shown;
    client_->set_member_list_shown(shown);
    bridge_.save_setting(MEMBER_LIST_SETTING, shown ? QStringLiteral("shown") : QStringLiteral("hidden"));
    emit member_list_changed();
}

void MainWindow::set_menu_bar_kept(bool kept)
{
    if (kept == menu_bar_kept_) {
        return;
    }

    menu_bar_kept_ = kept;
    menu_bar_shown_ = false;
    bridge_.save_setting(MENU_BAR_SETTING, kept ? QStringLiteral("shown") : QStringLiteral("hidden"));
    emit menu_bar_changed();
}

void MainWindow::hide_menu_bar_unless_kept()
{
    if (std::exchange(menu_bar_shown_, false)) {
        emit menu_bar_changed();
    }
}

QString MainWindow::theme() const
{
    return theme_name(theme_mode());
}

void MainWindow::set_theme(const QString& theme)
{
    apply_theme(theme_mode_named(theme));
}

QString MainWindow::version()
{
    return QCoreApplication::applicationVersion();
}

Popups* MainWindow::popups()
{
    return &Popups::instance();
}

QString MainWindow::sign_out_question()
{
    return SettingsDialog::sign_out_question() + QStringLiteral("\n\n") + SettingsDialog::sign_out_detail();
}

QString MainWindow::keys(const QVariant& sequence)
{
    if (sequence.typeId() == QMetaType::Int) {
        return QKeySequence { static_cast<QKeySequence::StandardKey>(sequence.toInt()) }.toString(QKeySequence::NativeText);
    }

    return QKeySequence { sequence.toString(), QKeySequence::PortableText }.toString(QKeySequence::NativeText);
}

void MainWindow::show_status(const QString& message)
{
    status_ = message;
    status_timer_.start();
    emit status_changed();
}

void MainWindow::join_guild()
{
    if (page_ != QStringLiteral("client")) {
        return;
    }

    auto* dialog = new JoinDialog { bridge_, this };

    connect(dialog, &JoinDialog::joined, this, [this](const QString& origin) {
        client_->select_guild(origin);
        show_status(qtTrId("menu.joined").arg(origin));
    });

    dialog->open();
}

void MainWindow::refresh_guild()
{
    if (has_guild()) {
        bridge_.refresh_guild(client_->current_origin());
    }
}

void MainWindow::toggle_debug()
{
    debug_->toggle();
}

void MainWindow::quit()
{
    QCoreApplication::quit();
}

bool MainWindow::open_menu_by_mnemonic(int key)
{
    QString letter = QKeySequence { key }.toString().toLower();

    if (rootObject() == nullptr || letter.size() != 1) {
        return false;
    }

    bool opened = false;
    QMetaObject::invokeMethod(rootObject(), "open_menu", Q_RETURN_ARG(bool, opened), Q_ARG(QString, letter));

    if (opened && !menu_bar_shown()) {
        menu_bar_shown_ = true;
        emit menu_bar_changed();
    }

    return opened;
}

bool MainWindow::event(QEvent* event)
{
    if (event->type() == QEvent::MouseButtonPress) {
        Popups::instance().pressed();
    }

    if (menu_bar_kept_) {
        return QQuickView::event(event);
    }

    if (event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);

        if (key->key() == Qt::Key_Alt) {
            alt_tapped_ = !key->isAutoRepeat() && (key->modifiers() & ~Qt::AltModifier) == Qt::NoModifier;
            return QQuickView::event(event);
        }

        alt_tapped_ = false;

        if (key->key() == Qt::Key_Escape && menu_bar_shown_) {
            hide_menu_bar_unless_kept();
        } else if (key->modifiers() == Qt::AltModifier && !menu_bar_shown_ && open_menu_by_mnemonic(key->key())) {
            return true;
        }
    } else if (event->type() == QEvent::KeyRelease) {
        auto* key = static_cast<QKeyEvent*>(event);

        if (key->key() == Qt::Key_Alt && !key->isAutoRepeat() && std::exchange(alt_tapped_, false)) {
            menu_bar_shown_ = !menu_bar_shown_;
            emit menu_bar_changed();
        }
    } else if (event->type() == QEvent::MouseButtonPress) {
        alt_tapped_ = false;
    }

    return QQuickView::event(event);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    // A shortcut with Alt (Alt+Left) is not a tap; the shortcut takes the key before the window sees it.
    if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(event)->key() != Qt::Key_Alt) {
        alt_tapped_ = false;
    }

    return QQuickView::eventFilter(watched, event);
}

void MainWindow::activation_changed()
{
    if (!isActive()) {
        hide_menu_bar_unless_kept();
        return;
    }

    if (page_ == QStringLiteral("client")) {
        bridge_.refresh_account();

        if (!client_->current_channel().isEmpty()) {
            notifications_->channel_read(client_->current_origin(), client_->current_channel());
        }
    }
}

void MainWindow::set_page(const QString& page)
{
    if (page != page_) {
        page_ = page;
        emit page_changed();
    }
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
    login_->show_message(message);
    set_page(QStringLiteral("login"));
}

void MainWindow::show_signed_in()
{
    set_page(QStringLiteral("client"));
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
    if (page_ != QStringLiteral("client")) {
        return;
    }

    if (settings_) {
        settings_->raise();
        settings_->activate();
        return;
    }

    auto* dialog = new SettingsDialog { bridge_, *voice_, account_, theme_mode(), member_list_, notifications_, this };

    connect(dialog, &SettingsDialog::theme_chosen, this, &MainWindow::apply_theme);
    connect(dialog, &SettingsDialog::member_list_chosen, this, &MainWindow::set_member_list);

    settings_ = dialog;
    dialog->open();
}

void MainWindow::open_guild_settings(const QString& origin)
{
    if (page_ != QStringLiteral("client") || guilds_->find(origin) == nullptr || client_->avatars() == nullptr) {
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

void MainWindow::open_current_guild_settings()
{
    if (has_guild()) {
        open_guild_settings(client_->current_origin());
    }
}

void MainWindow::leave_guild(const QString& origin)
{
    const GuildEntry* guild = guilds_->find(origin);

    if (guild == nullptr || leaving_ != 0 || owns(origin)) {
        return;
    }

    emit leave_asked(origin, guild->name());
}

void MainWindow::leave_current_guild()
{
    if (has_guild()) {
        leave_guild(client_->current_origin());
    }
}

void MainWindow::leave(const QString& origin)
{
    const GuildEntry* guild = guilds_->find(origin);

    if (guild == nullptr || leaving_ != 0 || owns(origin)) {
        return;
    }

    leaving_ = bridge_.leave_guild(origin);
    show_status(qtTrId("menu.leaving").arg(guild->name()));
}

SettingsDialog* MainWindow::settings() const
{
    return settings_;
}

NotificationCenter& MainWindow::notifications() const noexcept
{
    return *notifications_;
}

void MainWindow::sign_out()
{
    if (page_ == QStringLiteral("client")) {
        bridge_.sign_out();
    }
}

void MainWindow::apply_theme(ThemeMode mode)
{
    set_theme_mode(mode);
    setColor(theme_tokens().sidebar);
    bridge_.save_setting(THEME_SETTING, theme_name(mode));
    emit theme_changed();
}

void MainWindow::apply_settings(const QHash<QString, QString>& settings)
{
    set_theme_mode(theme_mode_named(settings.value(THEME_SETTING)));
    setColor(theme_tokens().sidebar);
    emit theme_changed();

    menu_bar_kept_ = settings.value(MENU_BAR_SETTING) == QStringLiteral("shown");
    menu_bar_shown_ = false;
    emit menu_bar_changed();

    member_list_ = settings.value(MEMBER_LIST_SETTING) != QStringLiteral("hidden");
    client_->set_member_list_shown(member_list_);
    emit member_list_changed();

    saved_tabs_ = settings.value(TABS_SETTING);
    client_->restore_tabs(saved_tabs_);
    notifications_->apply_settings(settings);
    EmojiPreferences::instance().restore(settings);
    SavedGifs::instance().restore(settings);
    LinkedImagePreference::instance().restore(settings);
}

} // namespace binguschat::ui
