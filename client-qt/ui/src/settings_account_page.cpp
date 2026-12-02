// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "avatar.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace binguschat::ui {

QString masked_email(const QString& email)
{
    qsizetype at = email.indexOf(u'@');

    if (at <= 0) {
        return email;
    }

    // A fixed number of dots: the length of the name is not shown either.
    return email.left(1) + QString { 4, QChar { 0x2022 } } + email.mid(at);
}

QWidget* SettingsDialog::build_account_page()
{
    auto* content = new QWidget { this };

    // The card: who this is, and the way to change how others see it.
    auto* card = new QFrame { content };
    card->setObjectName("account_card");
    card->setFrameShape(QFrame::StyledPanel);
    card->setAutoFillBackground(true);
    card->setBackgroundRole(QPalette::AlternateBase);

    card_avatar_ = new AvatarWidget { 80, card };
    card_avatar_->setObjectName("account_avatar");
    card_name_ = heading({ }, card, 1.3);
    card_handle_ = muted_label({ }, card);

    auto* edit_profile = new QPushButton { tr("Edit Profile"), card };
    connect(edit_profile, &QPushButton::clicked, this, [this] { show_page(Page::PROFILE); });

    auto* names = new QVBoxLayout;
    names->setSpacing(2);
    names->addStretch();
    names->addWidget(card_name_);
    names->addWidget(card_handle_);
    names->addStretch();

    auto* card_top = new QHBoxLayout;
    card_top->setSpacing(16);
    card_top->addWidget(card_avatar_);
    card_top->addLayout(names, 1);
    card_top->addWidget(edit_profile, 0, Qt::AlignVCenter);

    display_name_value_ = plain_label({ }, card);
    username_value_ = plain_label({ }, card);
    email_value_ = plain_label({ }, card);
    email_value_->setObjectName("email_value");

    auto* edit_display_name = new QPushButton { tr("Edit") };
    auto* edit_username = new QPushButton { tr("Edit") };
    edit_username->setObjectName("edit_username");
    email_reveal_ = new QPushButton { tr("Show") };
    email_reveal_->setObjectName("reveal_email");
    email_reveal_->setFlat(true);
    auto* edit_email = new QPushButton { tr("Edit") };
    edit_email->setObjectName("edit_email");
    email_edit_ = edit_email;

    auto* details = new QFrame { card };
    details->setFrameShape(QFrame::StyledPanel);
    details->setAutoFillBackground(true);
    details->setBackgroundRole(QPalette::Base);

    auto* details_layout = new QVBoxLayout { details };
    details_layout->setContentsMargins(16, 12, 16, 12);
    details_layout->setSpacing(14);
    details_layout->addWidget(detail_row(tr("Display Name"), display_name_value_, { edit_display_name }, details));
    details_layout->addWidget(detail_row(tr("Username"), username_value_, { edit_username }, details));
    details_layout->addWidget(detail_row(tr("Email"), email_value_, { email_reveal_, edit_email }, details));

    auto* card_layout = new QVBoxLayout { card };
    card_layout->setContentsMargins(16, 16, 16, 16);
    card_layout->setSpacing(16);
    card_layout->addLayout(card_top);
    card_layout->addWidget(details);

    connect(edit_display_name, &QPushButton::clicked, this, [this] {
        show_page(Page::PROFILE);
        display_name_->setFocus();
    });

    connect(edit_username, &QPushButton::clicked, this, &SettingsDialog::edit_username);
    connect(edit_email, &QPushButton::clicked, this, &SettingsDialog::edit_email);

    connect(email_reveal_, &QPushButton::clicked, this, [this] {
        email_shown_ = !email_shown_;
        set_account(account_);
    });

    // Password and recovery.
    auto* change_password = new QPushButton { tr("Change Password…"), content };
    change_password->setObjectName("change_password");
    auto* new_code = new QPushButton { tr("Generate New Recovery Code…"), content };
    new_code->setObjectName("regenerate_recovery_code");

    connect(change_password, &QPushButton::clicked, this, &SettingsDialog::change_password);
    connect(new_code, &QPushButton::clicked, this, &SettingsDialog::regenerate_recovery_code);

    // Removal.
    auto* remove = new QPushButton { tr("Delete Account…"), content };
    delete_account_ = remove;
    remove->setObjectName("delete_account");
    connect(remove, &QPushButton::clicked, this, &SettingsDialog::delete_account);

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    layout->addWidget(card);
    layout->addSpacing(8);
    layout->addWidget(rule(content));
    layout->addWidget(heading(tr("Password and Security"), content, 1.15));
    layout->addWidget(change_password, 0, Qt::AlignLeft);
    layout->addWidget(muted_label(tr("Changing your password signs you out on every device, this one included."), content));
    layout->addSpacing(8);
    layout->addWidget(caption(tr("Recovery Code"), content));
    layout->addWidget(muted_label(tr("Gets you back into your account if you forget your password. A new code replaces the old one."), content));
    layout->addWidget(new_code, 0, Qt::AlignLeft);
    layout->addSpacing(8);
    layout->addWidget(rule(content));
    layout->addWidget(heading(tr("Account Removal"), content, 1.15));
    layout->addWidget(muted_label(tr("Deleting your account cannot be undone. Your username is held for three months, then anyone may take it."), content));
    layout->addWidget(remove, 0, Qt::AlignLeft);

    return titled_page(tr("My Account"), content, this);
}

void SettingsDialog::edit_username()
{
    Child form { new AccountForm { bridge_, tr("Change Your Username"), tr("Usernames have 2–32 characters: a–z, 0–9 and _. You can change it once every 30 days."), this } };
    QLineEdit* username = form->add_field(tr("Username"), false, account_.username);
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(
        tr("Change Username"),
        [&] {
            static const QRegularExpression VALID { QStringLiteral("^[a-z0-9_]{2,32}$") };
            return VALID.match(username->text().toLower()).hasMatch() ? QString { } : tr("Use 2–32 characters: a–z, 0–9 and _.");
        },
        [&] { return bridge_.change_username(username->text().toLower(), password->text()); });

    form.exec();
}

void SettingsDialog::edit_email()
{
    bool adding = account_.email.isEmpty();
    Child form { new AccountForm { bridge_, adding ? tr("Add an Email") : tr("Change Your Email"),
        adding ? tr("We send a link to the address. It is added once you open it.")
               : tr("We send a link to the new address. Your current address stays until you open it."),
        this } };
    QLineEdit* email = form->add_field(adding ? tr("Email") : tr("New email"), false);
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(
        tr("Send Link"),
        [&] { return email->text().contains(u'@') ? QString { } : tr("Enter an email address."); },
        [&] { return bridge_.change_email(email->text().trimmed(), password->text()); });

    if (form.exec() == QDialog::Accepted) {
        QString text = form->email_sent() ? tr("A confirmation link was sent to %1. Open it to start using the new address.").arg(email->text().trimmed())
                                         : tr("The change was saved, but the email could not be sent right now. Try again later.");
        Child box { new QMessageBox { QMessageBox::Information, tr("Check Your Email"), text, QMessageBox::Ok, this } };
        static_cast<void>(box.exec());
    }
}

void SettingsDialog::change_password()
{
    Child form { new AccountForm { bridge_, tr("Change Your Password"), tr("You are signed out on every device, this one included, and sign in again with the new password."), this } };
    QLineEdit* current = form->add_field(tr("Current password"), true);
    QLineEdit* fresh = form->add_field(tr("New password"), true);
    QLineEdit* again = form->add_field(tr("Confirm new password"), true);

    form->set_submit(
        tr("Change Password"),
        [&] {
            if (fresh->text().toUcs4().size() < MIN_PASSWORD) {
                return tr("The new password needs at least %1 characters.").arg(MIN_PASSWORD);
            }

            return fresh->text() == again->text() ? QString { } : tr("The new passwords do not match.");
        },
        [&] { return bridge_.change_password(current->text(), fresh->text()); });

    // The window shows the login page next; the code stays above it until closed.
    if (form.exec() == QDialog::Accepted && !form->recovery_code().isEmpty()) {
        show_recovery_code(parentWidget() != nullptr ? parentWidget() : this, form->recovery_code(),
            tr("Your password was changed, and with it your recovery code."));
    }
}

void SettingsDialog::regenerate_recovery_code()
{
    Child form { new AccountForm { bridge_, tr("New Recovery Code"), tr("The code you have now stops working."), this } };
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(tr("Generate"), { }, [&] { return bridge_.regenerate_recovery_code(password->text()); });

    if (form.exec() == QDialog::Accepted && !form->recovery_code().isEmpty()) {
        show_recovery_code(this, form->recovery_code(), tr("This replaces your previous recovery code."));
    }
}

void SettingsDialog::delete_account()
{
    Child form { new AccountForm { bridge_, tr("Delete Account"),
        tr("This deletes %1 for good and cannot be undone. Guilds keep your messages under a deleted identity.").arg(QStringLiteral("@") + account_.username),
        this } };
    QLineEdit* confirm = form->add_field(tr("Type your username"), false);
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(
        tr("Delete Account"),
        [&] { return confirm->text().trimmed().toLower() == account_.username ? QString { } : tr("Type your username to confirm."); },
        [&] { return bridge_.delete_account(password->text()); });

    form.exec();
}

} // namespace binguschat::ui
