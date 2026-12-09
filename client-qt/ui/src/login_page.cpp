// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "login_page.hpp"

#include "bridge.hpp"
#include "build_config.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QQmlError>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace binguschat::ui {

LoginForm::LoginForm(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , issuer_ { default_issuer() }
{
    connect(&bridge_, &Bridge::signed_in, this, [this](quint64 request) {
        if (request != request_) {
            return;
        }

        // The password is not kept once it has done its job.
        request_ = 0;
        password_.clear();
        message_.clear();
        emit changed();
    });

    connect(&bridge_, &Bridge::sign_in_failed, this, [this](quint64 request, const QString& message) {
        if (request != request_) {
            return;
        }

        request_ = 0;
        message_ = message;
        emit changed();
        emit failed();
    });
}

void LoginForm::set_login(const QString& login)
{
    if (login != login_) {
        login_ = login;
        emit changed();
    }
}

void LoginForm::set_password(const QString& password)
{
    if (password != password_) {
        password_ = password;
        emit changed();
    }
}

void LoginForm::set_issuer(const QString& issuer)
{
    if (issuer != issuer_) {
        issuer_ = issuer;
        emit changed();
    }
}

QString LoginForm::default_issuer()
{
    return QString::fromUtf8(DEFAULT_ID_SERVER);
}

QString LoginForm::issuer() const
{
    QString issuer = issuer_.trimmed();
    return issuer.isEmpty() ? default_issuer() : issuer;
}

QString LoginForm::host() const
{
    QString host = QUrl::fromUserInput(issuer()).host();
    return host.isEmpty() ? issuer() : host;
}

bool LoginForm::can_submit() const
{
    return request_ == 0 && !login_.trimmed().isEmpty() && !password_.isEmpty();
}

void LoginForm::show_message(const QString& message)
{
    message_ = message;
    emit changed();
}

void LoginForm::submit()
{
    if (!can_submit()) {
        return;
    }

    quint64 request = bridge_.sign_in(issuer(), login_.trimmed(), password_);

    if (request == 0) {
        show_message(tr("Binguschat is busy. Try again."));
        return;
    }

    request_ = request;
    emit changed();
}

LoginPage::LoginPage(Bridge& bridge, QWidget* parent)
    : QWidget { parent }
    , form_ { new LoginForm { bridge, this } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    quick_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick_->setClearColor(theme_tokens().content);
    quick_->setFocusPolicy(Qt::StrongFocus);
    quick_->setInitialProperties({ { QStringLiteral("form"), QVariant::fromValue(form_) } });
    quick_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("LoginPage"));

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    setFocusProxy(quick_);
}

// The view goes before the form it shows.
LoginPage::~LoginPage()
{
    delete quick_;
}

void LoginPage::show_message(const QString& message)
{
    form_->show_message(message);
}

QString LoginPage::message() const
{
    return form_->message();
}

QString LoginPage::issuer() const
{
    return form_->issuer();
}

} // namespace binguschat::ui
