// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QPointF>
#include <QVariantMap>
#include <QWidget>
#include <QtQmlIntegration>

class QQuickWidget;

namespace binguschat::ui {

// A QML component in a widget layout, as tall as the component wants and as wide as its place.
class QuickPanel : public QWidget {
    Q_OBJECT

public:
    QuickPanel(const QString& component, const QVariantMap& properties, QWidget* parent = nullptr);
    ~QuickPanel() override;

    QuickPanel(const QuickPanel&) = delete;
    QuickPanel& operator=(const QuickPanel&) = delete;
    QuickPanel(QuickPanel&&) = delete;
    QuickPanel& operator=(QuickPanel&&) = delete;

    // A point in the component, on the screen.
    [[nodiscard]] QPoint global(QPointF position) const;

protected:
    void changeEvent(QEvent* event) override;

private:
    QQuickWidget* quick_ = nullptr;
};

// The guild's name over its channels, with a dot for its connection. Drawn by GuildTitleBar.qml.
class GuildTitle : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ClientPage")

    Q_PROPERTY(QString name READ name NOTIFY changed)

    // "connected", "pending" or "disconnected"; empty without a guild.
    Q_PROPERTY(QString connection READ connection NOTIFY changed)
    Q_PROPERTY(QString tip READ tip NOTIFY changed)

public:
    using QObject::QObject;

    [[nodiscard]] const QString& name() const noexcept { return name_; }
    [[nodiscard]] const QString& connection() const noexcept { return connection_; }
    [[nodiscard]] const QString& tip() const noexcept { return tip_; }
    void set(const QString& name, const QString& connection, const QString& tip);

    // `position` is in the view's coordinates.
    Q_INVOKABLE void request_menu(QPointF position);

signals:
    void changed();
    void menu_requested(QPointF position);

private:
    QString name_;
    QString connection_;
    QString tip_;
};

// The bottom of the channel column: the call, while there is one, over the account with its mute,
// deafen and settings buttons. Drawn by AccountBar.qml.
class AccountPanel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ClientPage")

    // name, handle, picture, presence (as Avatar.qml names it) and presence_tip.
    Q_PROPERTY(QVariantMap account READ account NOTIFY account_changed)

    Q_PROPERTY(bool muted READ muted NOTIFY voice_changed)
    Q_PROPERTY(bool deafened READ deafened NOTIFY voice_changed)

    // Empty without a call; else phase ("connecting", "connected" or "reconnecting"), text, where,
    // camera and screen (on or not), camera_tip and screen_tip (why not, when they cannot be used).
    Q_PROPERTY(QVariantMap call READ call NOTIFY call_changed)

    // The account row's height, without the call, set by the QML.
    Q_PROPERTY(int account_height READ account_height WRITE set_account_height NOTIFY account_height_changed)

public:
    using QObject::QObject;

    [[nodiscard]] const QVariantMap& account() const noexcept { return account_; }
    void set_account(const QVariantMap& account);

    [[nodiscard]] bool muted() const noexcept { return muted_; }
    [[nodiscard]] bool deafened() const noexcept { return deafened_; }
    void set_voice(bool muted, bool deafened);

    [[nodiscard]] const QVariantMap& call() const noexcept { return call_; }
    void set_call(const QVariantMap& call);

    [[nodiscard]] int account_height() const noexcept { return account_height_; }
    void set_account_height(int height);

    // Positions are in the view's coordinates.
    Q_INVOKABLE void choose_presence(QPointF position);
    Q_INVOKABLE void request_menu(QPointF position);

signals:
    void account_changed();
    void voice_changed();
    void call_changed();
    void account_height_changed();

    void presence_requested(QPointF position);
    void menu_requested(QPointF position);
    void mute_toggled();
    void deafen_toggled();
    void settings_requested();
    void camera_toggled();
    void screen_toggled();
    void leave_requested();

private:
    QVariantMap account_;
    bool muted_ = false;
    bool deafened_ = false;
    QVariantMap call_;
    int account_height_ = 0;
};

} // namespace binguschat::ui
