// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include <QClipboard>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace binguschat::ui {

AccountForm::AccountForm(Bridge& bridge, const QString& title, const QString& explanation, QWidget* parent)
    : QDialog { parent }
    , bridge_ { bridge }
{
    setWindowTitle(title);
    setMinimumWidth(420);

    fields_ = new QWidget { this };
    auto* form = new QFormLayout { fields_ };
    form->setContentsMargins(0, 0, 0, 0);

    error_ = plain_label({ }, this);
    error_->setObjectName("form_error");
    error_->hide();

    auto* buttons = new QDialogButtonBox { QDialogButtonBox::Cancel, this };
    cancel_ = buttons->button(QDialogButtonBox::Cancel);
    submit_ = buttons->addButton(QDialogButtonBox::Ok);
    submit_->setObjectName("form_submit");

    auto* layout = new QVBoxLayout { this };
    layout->addWidget(heading(title, this, 1.2));

    if (!explanation.isEmpty()) {
        layout->addWidget(muted_label(explanation, this));
    }

    layout->addWidget(fields_);
    layout->addWidget(error_);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(submit_, &QPushButton::clicked, this, &AccountForm::send);

    connect(&bridge_, &Bridge::account_action_done, this, [this](quint64 request, const QString& code, bool email_sent) {
        if (request != 0 && request == request_) {
            set_waiting(false);
            request_ = 0;
            recovery_code_ = code;
            email_sent_ = email_sent;
            accept();
        }
    });

    connect(&bridge_, &Bridge::account_action_failed, this, [this](quint64 request, const QString& message) {
        if (request == 0 || request != request_) {
            return;
        }

        request_ = 0;
        error_->setText(message);
        error_->show();
        set_waiting(false);

        // Most refusals are the password: it is the field to fix.
        if (auto fields = fields_->findChildren<QLineEdit*>(); !fields.isEmpty()) {
            fields.back()->setFocus();
            fields.back()->selectAll();
        }
    });
}

QLineEdit* AccountForm::add_field(const QString& label, bool secret, const QString& initial)
{
    auto* field = new QLineEdit { initial, fields_ };
    field->setEchoMode(secret ? QLineEdit::Password : QLineEdit::Normal);
    static_cast<QFormLayout*>(fields_->layout())->addRow(label, field);
    return field;
}

void AccountForm::set_submit(const QString& label, std::function<QString()> validate, std::function<quint64()> submit)
{
    submit_->setText(label);
    validate_ = std::move(validate);
    send_ = std::move(submit);
}

QString AccountForm::recovery_code() const
{
    return recovery_code_;
}

bool AccountForm::email_sent() const
{
    return email_sent_;
}

QString AccountForm::error() const
{
    return error_->isHidden() ? QString { } : error_->text();
}

void AccountForm::send()
{
    if (request_ != 0) {
        return;
    }

    if (QString problem = validate_ ? validate_() : QString { }; !problem.isEmpty()) {
        error_->setText(problem);
        error_->show();
        return;
    }

    request_ = send_();

    if (request_ == 0) {
        error_->setText(tr("Binguschat is busy. Try again."));
        error_->show();
        return;
    }

    // Waiting for the ID server.
    error_->hide();
    set_waiting(true);
}

void AccountForm::set_waiting(bool waiting)
{
    fields_->setEnabled(!waiting);
    submit_->setEnabled(!waiting);
    cancel_->setEnabled(!waiting);
}

void AccountForm::reject()
{
    if (request_ == 0) {
        QDialog::reject();
    }
}

bool ask_to_sign_out(QWidget* parent)
{
    Child box { new QMessageBox { QMessageBox::Question, SettingsDialog::tr("Log Out"), SettingsDialog::tr("Log out of Binguschat on this device?"),
        QMessageBox::Cancel, parent } };
    box->setObjectName("confirm_sign_out");
    box->setInformativeText(SettingsDialog::tr("You leave every guild on this device too. Your guilds keep your membership: sign in and "
                                               "join them again to come back. Unsent messages and drafts on this device are deleted."));

    QPushButton* confirm = box->addButton(SettingsDialog::tr("Log Out"), QMessageBox::DestructiveRole);
    confirm->setObjectName("confirm_sign_out_button");
    box->setDefaultButton(QMessageBox::Cancel);

    return box.exec() && box->clickedButton() == confirm;
}

void show_recovery_code(QWidget* parent, const QString& code, const QString& intro)
{
    auto* dialog = new QDialog { parent };
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("recovery_code_dialog");
    dialog->setWindowTitle(SettingsDialog::tr("Recovery Code"));
    dialog->setMinimumWidth(440);

    auto* field = new QLineEdit { code, dialog };
    field->setObjectName("recovery_code");
    field->setReadOnly(true);
    QFont mono = monospace_font();
    mono = scaled_font(mono, 1.2);
    field->setFont(mono);

    auto* copy = new QPushButton { SettingsDialog::tr("Copy"), dialog };
    QObject::connect(copy, &QPushButton::clicked, dialog, [code] { QGuiApplication::clipboard()->setText(code); });

    auto* row = new QHBoxLayout;
    row->addWidget(field, 1);
    row->addWidget(copy);

    auto* buttons = new QDialogButtonBox { QDialogButtonBox::Close, dialog };
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);

    auto* layout = new QVBoxLayout { dialog };
    layout->addWidget(heading(SettingsDialog::tr("Your new recovery code"), dialog, 1.2));
    layout->addWidget(plain_label(intro, dialog));
    layout->addLayout(row);
    layout->addWidget(muted_label(SettingsDialog::tr("Keep it somewhere safe, apart from your password: it is shown only this once. "
                                                     "With it you can get back into your account if you forget the password."),
        dialog));
    layout->addWidget(buttons);

    dialog->open();
}

} // namespace binguschat::ui
