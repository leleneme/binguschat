// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"

#include <QObject>
#include <QVariantList>
#include <QWidget>
#include <QtQmlIntegration>

class QQuickWidget;

namespace binguschat::ui {

class AvatarStore;

// What a member's profile shows, for its QML: who they are, where their account is, what they say
// about themselves, and their place in the guild. The window asks their ID server for what it
// publishes now, and shows what the guild last heard until it answers.
class ProfileView : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the profile card and window")

    // A window of its own rather than a card: a larger picture and its own buttons.
    Q_PROPERTY(bool window READ window CONSTANT)

    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString identity READ identity NOTIFY changed)
    Q_PROPERTY(QString host READ host CONSTANT)
    Q_PROPERTY(QString bio READ bio NOTIFY changed)
    Q_PROPERTY(QString avatar READ avatar NOTIFY changed)

    // Each with its name and color, or an invalid color for none.
    Q_PROPERTY(QVariantList roles READ roles CONSTANT)

    Q_PROPERTY(QString joined READ joined CONSTANT)

    // Why what is shown may not be the latest.
    Q_PROPERTY(QString note READ note NOTIFY changed)

public:
    // With `bridge`, a window that asks the ID server; without, a card.
    ProfileView(const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture, Bridge* bridge,
        QObject* parent = nullptr);

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] bool window() const noexcept { return bridge_ != nullptr; }
    [[nodiscard]] QString name() const;
    [[nodiscard]] QString identity() const;
    [[nodiscard]] QString host() const { return host_; }
    [[nodiscard]] QString bio() const { return bio_; }
    [[nodiscard]] QString avatar() const;
    [[nodiscard]] QVariantList roles() const { return roles_; }
    [[nodiscard]] QString joined() const { return joined_; }
    [[nodiscard]] QString note() const { return note_; }

    // The member's ID at their ID server, which is what an owner is named by.
    [[nodiscard]] QString user_id() const { return user_id_; }

    Q_INVOKABLE void copy_user_id();
    Q_INVOKABLE void view_profile();
    Q_INVOKABLE void close();

signals:
    void changed();
    void profile_requested(const QString& member_id);
    void close_requested();

private:
    Bridge* bridge_;
    AvatarStore& avatars_;
    bool valid_ = false;
    QString key_;
    QString user_id_;
    QString issuer_;
    QString avatar_url_;
    QString own_picture_;
    QString username_;
    QString display_name_;
    QString fallback_name_;
    bool owner_ = false;
    QString host_;
    QString bio_;
    QVariantList roles_;
    QString joined_;
    QString note_;
    quint64 request_ = 0;
};

// A member's profile in a small popup that closes on a click outside or Escape. It deletes itself
// when closed.
class ProfileCard : public QWidget {
    Q_OBJECT

public:
    // `own_picture` is the account's picture when the member is the user, else empty.
    ProfileCard(const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture, QWidget* parent);
    ~ProfileCard() override;

    // Shows the card beside `anchor` (global coordinates): to its left when `left`, else to its
    // right, kept on the screen.
    void popup(QPoint anchor, bool left);

    [[nodiscard]] QString user_id() const;

signals:
    // View Profile was chosen: open the member's profile window.
    void profile_requested(const QString& member_id);

private:
    ProfileView* view_;
    QQuickWidget* quick_;
};

// A member's profile in a window of its own. It deletes itself when closed.
class ProfileWindow : public QWidget {
    Q_OBJECT

public:
    // `own_picture` is the account's picture when the member is the user, else empty.
    ProfileWindow(Bridge& bridge, const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture,
        QWidget* parent);
    ~ProfileWindow() override;

private:
    ProfileView* view_;
    QQuickWidget* quick_;
};

} // namespace binguschat::ui
