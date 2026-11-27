// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QDialog>
#include <QString>

class QLabel;

namespace binguschat::ui {

class AvatarStore;
class AvatarWidget;

// A member's profile in a window of its own: what their ID server publishes now, once it answers,
// and meanwhile what the guild last heard, with their place in the guild below. It deletes itself
// when closed.
class ProfileWindow : public QDialog {
    Q_OBJECT

public:
    // `own_picture` is the account's picture when the member is the user, else empty.
    ProfileWindow(Bridge& bridge, const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture,
        QWidget* parent);

private:
    void show_profile(const QString& username, const QString& display_name, const QString& bio);
    void show_failure(bool not_found);
    void refresh_avatar();

    Bridge& bridge_;
    AvatarStore& avatars_;
    QString user_id_;
    QString issuer_;
    QString avatar_url_;
    QString name_;
    QString key_;
    QString own_picture_;
    quint64 request_ = 0;
    bool owner_ = false;

    AvatarWidget* avatar_ = nullptr;
    QLabel* name_label_ = nullptr;
    QLabel* identity_label_ = nullptr;
    QLabel* about_title_ = nullptr;
    QLabel* about_label_ = nullptr;
    QLabel* note_label_ = nullptr;
};

} // namespace binguschat::ui
