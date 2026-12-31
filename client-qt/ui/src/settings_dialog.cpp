// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"
#include "linked_images.hpp"
#include "settings_common.hpp"

#include "avatar.hpp"
#include "notifications.hpp"
#include "quick.hpp"
#include "voice_store.hpp"

#include <QQmlError>
#include <QQuickView>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr QSize MINIMUM_SIZE { 640, 480 };
    constexpr QSize INITIAL_SIZE { 920, 640 };

    // The shown microphone level falls this much per update at most, so it reads as a meter instead of flickering.
    constexpr float FALL_DB = 4;
    constexpr float MIN_DB = -100;
    constexpr float MAX_DB = 0;

    float clamp_db(float db)
    {
        return std::isfinite(db) ? std::clamp(db, MIN_DB, MAX_DB) : MIN_DB;
    }

} // namespace

SettingsDialog::SettingsDialog(Bridge& bridge, VoiceStore& voice, const AccountInfo& account, ThemeMode theme, bool member_list, NotificationCenter* notifications,
    QWindow* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , voice_ { voice }
    , notifications_ { notifications }
    , parent_ { parent }
    , account_ { account }
    , display_name_draft_ { account.display_name }
    , bio_draft_ { account.bio }
    , theme_ { theme }
    , member_list_ { member_list }
    , input_ { { qtTrId("settings.loading") }, 0, false }
    , output_ { { qtTrId("settings.loading") }, 0, false }
{
    view_ = new QQuickView { &quick_engine(), nullptr };
    view_->setTitle(qtTrId("settings.settings"));
    view_->setResizeMode(QQuickView::SizeRootObjectToView);
    view_->setColor(theme_tokens().content);
    view_->setMinimumSize(MINIMUM_SIZE);
    view_->resize(INITIAL_SIZE);
    view_->setModality(Qt::WindowModal);

    if (parent != nullptr) {
        view_->setTransientParent(parent);
    }

    view_->setInitialProperties({ { QStringLiteral("settings"), QVariant::fromValue(this) } });
    view_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("SettingsWindow"));

    for (const QQmlError& error : view_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    // The microphone stays open only while the window shows the Voice page.
    connect(view_, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) {
            voice_.check_microphone(core::MicrophoneCheck::OFF);
            deleteLater();
        }
    });

    connect(&bridge_, &Bridge::sessions_listed, this, [this](quint64 request, const QList<IdSessionRow>& sessions) {
        if (request == sessions_request_) {
            sessions_request_ = 0;
            show_sessions(sessions);
        }
    });

    connect(&bridge_, &Bridge::account_action_done, this, [this](quint64 request, const QString& recovery_code, bool email_sent) {
        if (request == 0) {
            return;
        }

        if (request == profile_request_) {
            profile_request_ = 0;
            set_profile_status(qtTrId("settings.saved"), false);
        } else if (request == end_request_) {
            end_request_ = 0;
            load_sessions();
        } else if (request == form_request_) {
            finish_form(recovery_code, email_sent);
        }
    });

    connect(&bridge_, &Bridge::account_action_failed, this, [this](quint64 request, const QString& message) {
        if (request == 0) {
            return;
        }

        if (request == profile_request_) {
            profile_request_ = 0;
            set_profile_status(message, true);
        } else if (request == sessions_request_ || request == end_request_) {
            sessions_request_ = 0;
            end_request_ = 0;
            sessions_status_ = message;
            emit sessions_changed();
        } else if (request == form_request_) {
            fail_form(message);
        }
    });

    connect(&voice_, &VoiceStore::processing_changed, this, &SettingsDialog::processing_changed);
    connect(&LinkedImagePreference::instance(), &LinkedImagePreference::changed, this, &SettingsDialog::linked_images_changed);
    connect(&voice_, &VoiceStore::hardware_encoding_changed, this, &SettingsDialog::hardware_encoding_changed);

    connect(&voice_, &VoiceStore::microphone_level, this, [this](float level_db, bool open) {
        mic_level_ = std::max(clamp_db(level_db), mic_level_ - FALL_DB);
        mic_open_ = open;
        emit mic_level_changed();
    });

    connect(&voice_, &VoiceStore::microphone_check_changed, this, &SettingsDialog::update_microphone_test);

    connect(&voice_, &VoiceStore::microphone_check_failed, this, [this](const QString& message) {
        microphone_test_status_ = message;
        emit microphone_test_changed();
    });

    connect(&voice_, &VoiceStore::call_changed, this, [this] {
        update_microphone_test();
        update_meter();
    });

    connect(&bridge_, &Bridge::audio_devices_listed, this,
        [this](quint64 request, core::AudioKind kind, const QStringList& devices, const QString& current) {
            device_lists_.remove(request);
            device_selections_.remove(request);
            show_devices(kind, devices, current);
        });

    // A list that failed has nothing to show. A device the engine refused is not the one in use: show the one
    // that is, unless there is no audio to ask.
    connect(&bridge_, &Bridge::voice_failed, this, [this](quint64 request, const QString& code, const QString&) {
        if (request == 0) {
            return;
        }

        if (auto list = device_lists_.find(request); list != device_lists_.end()) {
            show_devices(list.value(), { }, { });
            device_lists_.erase(list);
            return;
        }

        if (auto selection = device_selections_.find(request); selection != device_selections_.end()) {
            core::AudioKind kind = selection.value();
            device_selections_.erase(selection);

            if (code != QStringLiteral("audio_unavailable")) {
                load_devices(kind);
            }
        }
    });
}

SettingsDialog::~SettingsDialog()
{
    // The window's items bind to this object, so they must go first.
    delete view_;

    if (!crop_source_.isEmpty()) {
        release_image(crop_source_);
    }
}

void SettingsDialog::open()
{
    view_->show();
}

void SettingsDialog::raise()
{
    view_->raise();
}

void SettingsDialog::activate()
{
    view_->requestActivate();
}

void SettingsDialog::close()
{
    view_->close();
}

QWindow* SettingsDialog::window() const
{
    return view_;
}

int SettingsDialog::max_display_name()
{
    return MAX_DISPLAY_NAME;
}

int SettingsDialog::max_bio()
{
    return MAX_BIO;
}

void SettingsDialog::set_account(const AccountInfo& account)
{
    bool profile_unchanged = display_name_draft_ == account_.display_name && bio_draft_ == account_.bio;
    account_ = account;

    // What the user is typing stays; an untouched form shows the account as it is now.
    if (profile_unchanged) {
        display_name_draft_ = account.display_name;
        bio_draft_ = account.bio;
        emit display_name_draft_changed();
        emit bio_draft_changed();
    }

    emit account_changed();
    emit profile_changed();
}

void SettingsDialog::show_page(Page page)
{
    set_page(page);
}

void SettingsDialog::set_page(Page page)
{
    if (page == page_) {
        return;
    }

    page_ = page;
    emit page_changed();

    update_meter();

    if (page == Page::VOICE) {
        load_devices();
    }

    if (page == Page::DEVICES && sessions_request_ == 0) {
        load_sessions();
    }
}

void SettingsDialog::confirm_sign_out()
{
    emit sign_out_requested();
}

QString SettingsDialog::name() const
{
    return account_.name();
}

QString SettingsDialog::username() const
{
    return account_.username;
}

QString SettingsDialog::handle() const
{
    return QStringLiteral("@") + account_.username;
}

QString SettingsDialog::display_name_text() const
{
    return account_.display_name.isEmpty() ? qtTrId("settings.not_set") : account_.display_name;
}

QString SettingsDialog::avatar() const
{
    return avatar_url(account_.avatar_file, account_.name(), account_.id);
}

bool SettingsDialog::has_email() const
{
    return !account_.email.isEmpty();
}

QString SettingsDialog::email_text() const
{
    QString email = account_.email.isEmpty() ? qtTrId("settings.none") : email_shown_ ? account_.email : masked_email(account_.email);

    if (!account_.email.isEmpty() && (account_.activation_pending || !account_.email_verified)) {
        email += qtTrId("settings.not_verified");
    }

    return email;
}

void SettingsDialog::toggle_email_shown()
{
    email_shown_ = !email_shown_;
    emit account_changed();
}

void SettingsDialog::sign_out()
{
    bridge_.sign_out();
}

QVariantList SettingsDialog::theme_choices() const
{
    struct Choice {
        QString label;
        ThemeMode mode;
    };

    QVariantList choices;

    for (const Choice& choice : { Choice { qtTrId("settings.follow_system"), ThemeMode::SYSTEM }, Choice { qtTrId("settings.light"), ThemeMode::LIGHT },
             Choice { qtTrId("settings.dark"), ThemeMode::DARK } }) {
        choices.append(QVariantMap { { QStringLiteral("label"), choice.label }, { QStringLiteral("value"), static_cast<int>(choice.mode) } });
    }

    return choices;
}

// Appearance follows the choices right away, like the View menu.
void SettingsDialog::choose_theme(int mode)
{
    theme_ = static_cast<ThemeMode>(mode);
    emit theme_changed();
    emit theme_chosen(theme_);
}

bool SettingsDialog::linked_images() const
{
    return LinkedImagePreference::instance().load_all();
}

void SettingsDialog::set_linked_images(bool load)
{
    LinkedImagePreference::instance().set_load_all(load);
}

void SettingsDialog::choose_member_list(bool shown)
{
    member_list_ = shown;
    emit member_list_changed();
    emit member_list_chosen(shown);
}

bool SettingsDialog::notifier_available() const
{
    return notifications_ != nullptr && notifications_->notifier().available();
}

QVariantList SettingsDialog::notify_choices() const
{
    struct Choice {
        QString label;
        NotifyLevel level;
    };

    QVariantList choices;

    for (const Choice& choice : { Choice { qtTrId("settings.all_messages"), NotifyLevel::ALL }, Choice { qtTrId("settings.only_mentions_me"), NotifyLevel::MENTIONS },
             Choice { qtTrId("settings.nothing"), NotifyLevel::NOTHING } }) {
        choices.append(QVariantMap { { QStringLiteral("label"), choice.label }, { QStringLiteral("value"), static_cast<int>(choice.level) } });
    }

    return choices;
}

bool SettingsDialog::notifications_enabled() const
{
    return notifications_ != nullptr && notifications_->enabled();
}

void SettingsDialog::set_notifications_enabled(bool enabled)
{
    if (notifications_ != nullptr) {
        notifications_->set_enabled(enabled);
        emit notifications_changed();
    }
}

int SettingsDialog::notify_level() const
{
    return notifications_ != nullptr ? static_cast<int>(notifications_->default_level()) : 0;
}

void SettingsDialog::set_notify_level(int level)
{
    if (notifications_ != nullptr) {
        notifications_->set_default_level(static_cast<NotifyLevel>(level));
        emit notifications_changed();
    }
}

void SettingsDialog::show_test_notification()
{
    if (notifications_ != nullptr) {
        notifications_->show_test();
    }
}

} // namespace binguschat::ui
