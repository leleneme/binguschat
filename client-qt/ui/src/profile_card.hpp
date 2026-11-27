// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QFrame>
#include <QString>

namespace binguschat::ui {

class AvatarStore;
class AvatarWidget;

// A member's profile in a small popup that closes on a click outside or Escape. It deletes itself
// when closed.
class ProfileCard : public QFrame {
    Q_OBJECT

public:
    // `own_picture` is the account's picture when the member is the user, else empty.
    ProfileCard(const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture, QWidget* parent);

    // Shows the card beside `anchor` (global coordinates): to its left when `left`, else to its
    // right, kept on the screen.
    void popup(QPoint anchor, bool left);

    // The member's ID at their ID server, which is what an owner is named by.
    [[nodiscard]] const QString& user_id() const noexcept;

signals:
    // View Profile was chosen: open the member's profile window.
    void profile_requested(const QString& member_id);

private:
    void refresh_avatar();

    QString user_id_;
    QString issuer_;
    QString avatar_url_;
    QString name_;
    QString key_;
    QString own_picture_;
    AvatarStore& avatars_;
    AvatarWidget* avatar_ = nullptr;
};

} // namespace binguschat::ui
