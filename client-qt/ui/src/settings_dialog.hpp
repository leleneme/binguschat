// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"
#include "style.hpp"

#include <QDialog>
#include <QHash>
#include <QImage>

#include <expected>
#include <functional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTreeWidget;

namespace binguschat::ui {

class AvatarWidget;
class MicrophoneMeter;
class NotificationCenter;
class VoiceStore;

// An image made ready for the ID server: square, at most 1024 pixels wide, as PNG, or JPEG when the
// PNG would pass 5 MiB.
struct PreparedAvatar {
    QByteArray image;
    QString content_type;
};

// A picture file, turned the right way up; animated pictures are refused.
[[nodiscard]] std::expected<QImage, QString> read_avatar(const QString& path);

// A square picture (anything else keeps its middle), made ready for the ID server.
[[nodiscard]] std::expected<PreparedAvatar, QString> encode_avatar(QImage image);

// Both, keeping the middle: for pictures nobody cropped.
[[nodiscard]] std::expected<PreparedAvatar, QString> prepare_avatar(const QString& path);

// "l••••@example.com": enough to recognize the address, not enough to read it over a shoulder.
[[nodiscard]] QString masked_email(const QString& email);

// A small form for one account change that needs the password: it sends the change, stays open
// while the ID server answers, and shows why it was refused. Accepted once the change is done.
class AccountForm : public QDialog {
    Q_OBJECT

public:
    AccountForm(Bridge& bridge, const QString& title, const QString& explanation, QWidget* parent = nullptr);

    QLineEdit* add_field(const QString& label, bool secret, const QString& initial = { });

    // `validate` returns why the fields cannot be sent (empty when they can); `submit` sends them
    // and returns the request.
    void set_submit(const QString& label, std::function<QString()> validate, std::function<quint64()> submit);

    // From the answer: a new recovery code, and whether a confirmation email went out.
    [[nodiscard]] QString recovery_code() const;
    [[nodiscard]] bool email_sent() const;
    [[nodiscard]] QString error() const;

    // Ignored while the change is on its way: its answer, a new recovery code say, is shown only here.
    void reject() override;

private:
    void send();
    void set_waiting(bool waiting);

    Bridge& bridge_;
    QWidget* fields_ = nullptr;
    QLabel* error_ = nullptr;
    QPushButton* submit_ = nullptr;
    QPushButton* cancel_ = nullptr;
    std::function<QString()> validate_;
    std::function<quint64()> send_;
    quint64 request_ = 0;
    QString recovery_code_;
    bool email_sent_ = false;
};

// Asks before signing out on purpose; true to go ahead.
[[nodiscard]] bool ask_to_sign_out(QWidget* parent);

// Shows a new recovery code once, with a way to copy it. Not modal to the code that shows it.
void show_recovery_code(QWidget* parent, const QString& code, const QString& intro);

// User and app settings, laid out like Discord's: sections on the left (the account, its profile,
// signed-in devices, appearance, and Log Out), the selected one on the right.
class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    enum class Page {
        ACCOUNT,
        PROFILE,
        DEVICES,
        APPEARANCE,
        NOTIFICATIONS,
        VOICE,
    };

    // Without `notifications`, the Notifications page only says they are not available.
    SettingsDialog(Bridge& bridge, VoiceStore& voice, const AccountInfo& account, ThemeMode theme, bool member_list, NotificationCenter* notifications,
        QWidget* parent = nullptr);

    void set_account(const AccountInfo& account);
    void show_page(Page page);
    [[nodiscard]] Page page() const;

    // The Log Out entry: asks, then signs out.
    void confirm_sign_out();

protected:
    void changeEvent(QEvent* event) override;

signals:
    void theme_chosen(binguschat::ui::ThemeMode mode);
    void member_list_chosen(bool shown);

private:
    QWidget* build_account_page();
    QWidget* build_profile_page();
    QWidget* build_devices_page();
    QWidget* build_appearance_page();
    QWidget* build_notifications_page();
    QWidget* build_voice_page();
    void load_devices();
    void load_devices(core::AudioKind kind);
    void update_meter();

    void edit_username();
    void edit_email();
    void change_password();
    void regenerate_recovery_code();
    void delete_account();
    void apply_error_colors();
    void sign_out_everywhere();

    void choose_avatar();
    void save_profile();
    void reset_profile();
    void update_profile_buttons();
    void load_sessions();
    void show_sessions(const QList<IdSessionRow>& sessions);

    Bridge& bridge_;
    VoiceStore& voice_;
    NotificationCenter* notifications_ = nullptr;
    AccountInfo account_;

    QListWidget* sections_ = nullptr;
    QListWidgetItem* log_out_ = nullptr;
    QPushButton* delete_account_ = nullptr;
    QStackedWidget* pages_ = nullptr;

    AvatarWidget* side_avatar_ = nullptr;
    QLabel* side_name_ = nullptr;

    // My Account.
    AvatarWidget* card_avatar_ = nullptr;
    QLabel* card_name_ = nullptr;
    QLabel* card_handle_ = nullptr;
    QLabel* display_name_value_ = nullptr;
    QLabel* username_value_ = nullptr;
    QLabel* email_value_ = nullptr;
    QPushButton* email_reveal_ = nullptr;
    bool email_shown_ = false;

    // Profile.
    AvatarWidget* profile_avatar_ = nullptr;
    QPushButton* remove_avatar_ = nullptr;
    QLineEdit* display_name_ = nullptr;
    QPlainTextEdit* bio_ = nullptr;
    QLabel* bio_count_ = nullptr;
    QPushButton* save_profile_ = nullptr;
    QPushButton* reset_profile_ = nullptr;
    QLabel* profile_status_ = nullptr;
    quint64 profile_request_ = 0;

    // Devices.
    QTreeWidget* sessions_ = nullptr;
    QPushButton* end_session_ = nullptr;
    QLabel* sessions_status_ = nullptr;
    quint64 sessions_request_ = 0;
    quint64 end_request_ = 0;

    // Appearance.
    QButtonGroup* themes_ = nullptr;
    QCheckBox* member_list_ = nullptr;

    // Voice & Audio.
    QComboBox* input_device_ = nullptr;
    QComboBox* output_device_ = nullptr;
    QCheckBox* echo_cancellation_ = nullptr;
    QCheckBox* noise_suppression_ = nullptr;
    QCheckBox* auto_gain_ = nullptr;
    QProgressBar* level_ = nullptr;
    MicrophoneMeter* meter_ = nullptr;

    // Device requests not answered yet, for the answers that failed.
    QHash<quint64, core::AudioKind> device_lists_;
    QHash<quint64, core::AudioKind> device_selections_;
};

} // namespace binguschat::ui
