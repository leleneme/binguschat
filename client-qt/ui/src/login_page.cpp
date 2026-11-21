// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "login_page.hpp"
#include "style.hpp"

#include "bridge.hpp"
#include "build_config.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace binguschat::ui {

namespace {

    constexpr int FORM_WIDTH = 340;

} // namespace

LoginPage::LoginPage(Bridge& bridge, QWidget* parent)
    : QWidget { parent }
    , bridge_ { bridge }
{
    // The form sits in a fixed-width column in the middle of the page.
    auto* column = new QWidget { this };
    column->setFixedWidth(FORM_WIDTH);

    auto* title = new QLabel { tr("Sign in to Binguschat"), column };
    QFont title_font = title->font();
    title_font = scaled_font(title_font, 1.4);
    title_font = bold_font(title_font);
    title->setFont(title_font);

    // Reasons and errors; servers' messages may be in it, so it never renders rich text.
    message_ = new QLabel { column };
    message_->setTextFormat(Qt::PlainText);
    message_->setWordWrap(true);
    message_->hide();

    login_ = new QLineEdit { column };
    login_->setObjectName("login");

    password_ = new QLineEdit { column };
    password_->setObjectName("password");
    password_->setEchoMode(QLineEdit::Password);

    // Advanced: a disclosure button that shows or hides the rows under it.
    advanced_ = new QToolButton { column };
    advanced_->setObjectName("advanced");
    advanced_->setText(tr("&Advanced"));
    advanced_->setAutoRaise(true);
    advanced_->setArrowType(Qt::RightArrow);
    advanced_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    issuer_ = new QLineEdit { QString::fromUtf8(DEFAULT_ID_SERVER), column };
    issuer_->setObjectName("issuer");
    issuer_->setPlaceholderText(QString::fromUtf8(DEFAULT_ID_SERVER));

    // One form, so every field lines up whether Advanced is open or not.
    fields_ = new QFormLayout { };
    fields_->addRow(tr("&Email or username:"), login_);
    fields_->addRow(tr("&Password:"), password_);
    fields_->addRow(advanced_);
    fields_->addRow(tr("&Identity provider:"), issuer_);
    fields_->setRowVisible(issuer_, false);

    submit_ = new QPushButton { tr("Sign in"), column };
    submit_->setObjectName("submit");
    submit_->setDefault(true);
    submit_->setEnabled(false);

    auto* buttons = new QHBoxLayout { };
    buttons->addStretch();
    buttons->addWidget(submit_);

    auto* column_layout = new QVBoxLayout { column };
    column_layout->setContentsMargins(0, 0, 0, 0);
    column_layout->addWidget(title);
    column_layout->addWidget(message_);
    column_layout->addLayout(fields_);
    column_layout->addLayout(buttons);

    auto* layout = new QVBoxLayout { this };
    layout->addWidget(column, 0, Qt::AlignCenter);

    connect(advanced_, &QToolButton::clicked, this, [this] {
        bool open = advanced_->arrowType() == Qt::RightArrow;
        advanced_->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        fields_->setRowVisible(issuer_, open);
    });

    connect(login_, &QLineEdit::textChanged, this, &LoginPage::update_submit);
    connect(password_, &QLineEdit::textChanged, this, &LoginPage::update_submit);
    connect(submit_, &QPushButton::clicked, this, &LoginPage::submit);
    connect(login_, &QLineEdit::returnPressed, this, &LoginPage::submit);
    connect(password_, &QLineEdit::returnPressed, this, &LoginPage::submit);
    connect(issuer_, &QLineEdit::returnPressed, this, &LoginPage::submit);

    connect(&bridge_, &Bridge::signed_in, this, [this](quint64 request) {
        if (request != request_) {
            return;
        }

        // The password is not kept once it has done its job.
        password_->clear();
        message_->hide();
        set_busy(false);
    });

    connect(&bridge_, &Bridge::sign_in_failed, this, [this](quint64 request, const QString& message) {
        if (request != request_) {
            return;
        }

        set_busy(false);
        show_message(message);
        password_->setFocus();
        password_->selectAll();
    });

    setFocusProxy(login_);
}

void LoginPage::show_message(const QString& message)
{
    message_->setText(message);
    message_->setVisible(!message.isEmpty());
}

QString LoginPage::message() const
{
    return message_->isVisible() ? message_->text() : QString { };
}

QString LoginPage::issuer() const
{
    QString issuer = issuer_->text().trimmed();
    return issuer.isEmpty() ? QString::fromUtf8(DEFAULT_ID_SERVER) : issuer;
}

void LoginPage::submit()
{
    if (request_ != 0 || !submit_->isEnabled()) {
        return;
    }

    quint64 request = bridge_.sign_in(issuer(), login_->text().trimmed(), password_->text());

    if (request == 0) {
        show_message(tr("Binguschat is busy. Try again."));
        return;
    }

    request_ = request;
    set_busy(true);
}

void LoginPage::set_busy(bool busy)
{
    if (!busy) {
        request_ = 0;
    }

    for (QWidget* widget : { static_cast<QWidget*>(login_), static_cast<QWidget*>(password_), static_cast<QWidget*>(issuer_),
             static_cast<QWidget*>(advanced_) }) {
        widget->setEnabled(!busy);
    }

    submit_->setText(busy ? tr("Signing in…") : tr("Sign in"));
    update_submit();
}

void LoginPage::update_submit()
{
    submit_->setEnabled(request_ == 0 && !login_->text().trimmed().isEmpty() && !password_->text().isEmpty());
}

} // namespace binguschat::ui
