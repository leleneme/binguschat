// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "join_dialog.hpp"

#include "bridge.hpp"
#include "settings_common.hpp"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMetaMethod>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace binguschat::ui {

JoinDialog::JoinDialog(Bridge& bridge, QWidget* parent)
    : QDialog { parent }
    , bridge_ { bridge }
{
    setWindowTitle(tr("Join a Guild"));

    auto* intro = new QLabel { tr("Enter the guild's address, and its invite code if it needs one."), this };
    intro->setWordWrap(true);

    address_ = new QLineEdit { this };
    address_->setObjectName("address");
    address_->setPlaceholderText(tr("guild.example.org"));

    invite_ = new QLineEdit { this };
    invite_->setObjectName("invite");
    invite_->setPlaceholderText(tr("Optional"));

    auto* fields = new QFormLayout { };
    fields->addRow(tr("&Address:"), address_);
    fields->addRow(tr("&Invite code:"), invite_);

    // Errors; guilds' own messages may be in it, so it never renders rich text.
    message_ = new QLabel { this };
    message_->setObjectName("form_error");
    message_->setTextFormat(Qt::PlainText);
    message_->setWordWrap(true);
    message_->hide();

    buttons_ = new QDialogButtonBox { QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this };
    buttons_->button(QDialogButtonBox::Ok)->setText(tr("Join"));
    buttons_->button(QDialogButtonBox::Ok)->setObjectName("join");

    auto* layout = new QVBoxLayout { this };
    layout->addWidget(intro);
    layout->addLayout(fields);
    layout->addWidget(message_);
    layout->addWidget(buttons_);
    setMinimumWidth(380);

    connect(buttons_, &QDialogButtonBox::accepted, this, &JoinDialog::submit);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(address_, &QLineEdit::textChanged, this, &JoinDialog::update_submit);

    connect(&bridge_, &Bridge::origin_change_requested, this, &JoinDialog::ask_origin_change);

    connect(&bridge_, &Bridge::guild_joined, this, [this](quint64 request, const QString& origin) {
        if (request != request_) {
            return;
        }

        joined_ = origin;
        set_busy(false);
        accept();
    });

    connect(&bridge_, &Bridge::guild_join_failed, this, [this](quint64 request, const QString& message) {
        if (request != request_) {
            return;
        }

        set_busy(false);
        show_message(message);
        address_->setFocus();
    });

    update_submit();
}

QString JoinDialog::message() const
{
    return message_->isVisible() ? message_->text() : QString { };
}

QString JoinDialog::joined_origin() const
{
    return joined_;
}

void JoinDialog::submit()
{
    if (request_ != 0 || address_->text().trimmed().isEmpty()) {
        return;
    }

    message_->hide();
    quint64 request = bridge_.join_guild(address_->text(), invite_->text());

    if (request == 0) {
        show_message(tr("Binguschat is busy. Try again."));
        return;
    }

    request_ = request;
    set_busy(true);
}

// The dialog grows to fit the message rather than squeezing the fields.
void JoinDialog::show_message(const QString& text)
{
    message_->setText(text);
    message_->show();
    layout()->activate();

    int needed = layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width()) : layout()->totalSizeHint().height();
    resize(width(), std::max(height(), needed));
}

void JoinDialog::set_busy(bool busy)
{
    if (!busy) {
        request_ = 0;
    }

    address_->setEnabled(!busy);
    invite_->setEnabled(!busy);
    buttons_->button(QDialogButtonBox::Ok)->setText(busy ? tr("Joining…") : tr("Join"));
    update_submit();
}

void JoinDialog::update_submit()
{
    buttons_->button(QDialogButtonBox::Ok)->setEnabled(request_ == 0 && !address_->text().trimmed().isEmpty());
}

void JoinDialog::ask_origin_change(quint64 request, const QString& from, const QString& to)
{
    if (request != request_) {
        return;
    }

    if (isSignalConnected(QMetaMethod::fromSignal(&JoinDialog::confirm_origin_change))) {
        bool accept = false;
        emit confirm_origin_change(from, to, accept);
        bridge_.answer_origin_change(request, accept);
        return;
    }

    // The question runs its own event loop: not inside the delivery of events. A dialog that closed
    // meanwhile says no.
    QTimer::singleShot(0, &bridge_, [self = QPointer { this }, &bridge = bridge_, request, from, to] {
        auto answer = self ? ask(self, tr("Guild Moved"), tr("The guild at %1 says its address is now %2.\n\nContinue to %2?").arg(from, to),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                           : std::nullopt;

        bridge.answer_origin_change(request, answer == QMessageBox::Yes);
    });
}

} // namespace binguschat::ui
