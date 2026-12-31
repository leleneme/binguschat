// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include <QQuickView>
#include <QRegularExpression>
#include <QWindow>
#include <QWindow>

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

void SettingsDialog::clear_form_error()
{
    set_form_error({ });
}

void SettingsDialog::set_form_error(const QString& message)
{
    form_error_ = message;
    emit form_changed();
}

void SettingsDialog::submit_form(Form form, const QStringList& values)
{
    if (form_request_ != 0) {
        return;
    }

    auto field = [&](qsizetype index) { return index < values.size() ? values[index] : QString { }; };

    QString problem;
    quint64 request = 0;
    form_ = form;

    switch (form) {
    case Form::USERNAME: {
        static const QRegularExpression VALID { QStringLiteral("^[a-z0-9_]{2,32}$") };
        QString username = field(0).toLower();

        if (VALID.match(username).hasMatch()) {
            request = bridge_.change_username(username, field(1));
        } else {
            problem = qtTrId("account.use_2_32_characters");
        }

        break;
    }
    case Form::EMAIL:
        form_email_ = field(0).trimmed();

        if (field(0).contains(u'@')) {
            request = bridge_.change_email(form_email_, field(1));
        } else {
            problem = qtTrId("account.enter_email_address");
        }

        break;
    case Form::PASSWORD:
        if (field(1).toUcs4().size() < MIN_PASSWORD) {
            problem = qtTrId("account.new_password_needs_at").arg(MIN_PASSWORD);
        } else if (field(1) != field(2)) {
            problem = qtTrId("account.new_passwords_do_not");
        } else {
            request = bridge_.change_password(field(0), field(1));
        }

        break;
    case Form::RECOVERY_CODE:
        request = bridge_.regenerate_recovery_code(field(0));
        break;
    case Form::DELETE_ACCOUNT:
        if (field(0).trimmed().toLower() == account_.username) {
            request = bridge_.delete_account(field(1));
        } else {
            problem = qtTrId("account.type_username_confirm");
        }

        break;
    case Form::SIGN_OUT_EVERYWHERE:
        request = bridge_.sign_out_everywhere(field(0));
        break;
    }

    if (problem.isEmpty() && request == 0) {
        problem = qtTrId("account.binguschat_busy_try_again");
    }

    if (!problem.isEmpty()) {
        set_form_error(problem);
        return;
    }

    // Waiting for the ID server.
    form_request_ = request;
    set_form_error({ });
}

void SettingsDialog::finish_form(const QString& recovery_code, bool email_sent)
{
    form_request_ = 0;
    form_error_.clear();
    emit form_changed();
    emit form_done();

    if (form_ == Form::EMAIL) {
        emit email_link_sent(email_sent, form_email_);
    }

    if (recovery_code.isEmpty()) {
        return;
    }

    // The main window shows the login page next; the code stays above it until closed.
    if (form_ == Form::PASSWORD) {
        QObject* owner = parent_ != nullptr ? static_cast<QObject*>(parent_.data()) : this;
        QWindow* over = parent_ != nullptr ? parent_.data() : view_;
        show_recovery_code(owner, over, recovery_code, qtTrId("account.password_changed_with_recovery"));
    } else if (form_ == Form::RECOVERY_CODE) {
        show_recovery_code(this, view_, recovery_code, qtTrId("account.replaces_previous_recovery_code"));
    }
}

void SettingsDialog::fail_form(const QString& message)
{
    form_request_ = 0;
    set_form_error(message);
    emit form_failed();
}

} // namespace binguschat::ui
