// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QObject>
#include <QWidget>
#include <QtQmlIntegration>

class QQuickWidget;

namespace binguschat::ui {

class Bridge;

// The sign-in form, for its QML: email or username, password, and the ID server, which is the
// build's default (BINGUSCHAT_DEFAULT_ID_SERVER) unless changed under Advanced.
class LoginForm : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by LoginPage")

    Q_PROPERTY(QString login READ login WRITE set_login NOTIFY changed)
    Q_PROPERTY(QString password READ password WRITE set_password NOTIFY changed)
    Q_PROPERTY(QString issuer READ issuer_text WRITE set_issuer NOTIFY changed)
    Q_PROPERTY(QString default_issuer READ default_issuer CONSTANT)

    // The host of the ID server a sign-in would use now.
    Q_PROPERTY(QString host READ host NOTIFY changed)

    // Why the user is here or why signing in failed; it may hold a server's own words.
    Q_PROPERTY(QString message READ message NOTIFY changed)

    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool can_submit READ can_submit NOTIFY changed)

public:
    explicit LoginForm(Bridge& bridge, QObject* parent = nullptr);

    [[nodiscard]] QString login() const { return login_; }
    void set_login(const QString& login);
    [[nodiscard]] QString password() const { return password_; }
    void set_password(const QString& password);
    [[nodiscard]] QString issuer_text() const { return issuer_; }
    void set_issuer(const QString& issuer);
    [[nodiscard]] static QString default_issuer();
    [[nodiscard]] QString host() const;
    [[nodiscard]] QString message() const { return message_; }
    [[nodiscard]] bool busy() const noexcept { return request_ != 0; }
    [[nodiscard]] bool can_submit() const;

    // The ID server a sign-in would use now.
    [[nodiscard]] QString issuer() const;

    void show_message(const QString& message);

    Q_INVOKABLE void submit();

signals:
    void changed();

    // Signing in was refused: the password is the field to fix.
    void failed();

private:
    Bridge& bridge_;

    // The sign-in in flight; 0 when none is.
    quint64 request_ = 0;

    QString login_;
    QString password_;
    QString issuer_;
    QString message_;
};

// The page the window shows while signed out: the sign-in form on a card in its middle.
class LoginPage : public QWidget {
    Q_OBJECT

public:
    explicit LoginPage(Bridge& bridge, QWidget* parent = nullptr);
    ~LoginPage() override;

    // Shows a message above the form, such as why the user was signed out.
    void show_message(const QString& message);

    [[nodiscard]] QString message() const;

    // The ID server a sign-in would use now.
    [[nodiscard]] QString issuer() const;

    [[nodiscard]] LoginForm* form() const noexcept { return form_; }

private:
    LoginForm* form_;
    QQuickWidget* quick_;
};

} // namespace binguschat::ui
