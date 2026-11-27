// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QDialog>
#include <QString>

#include <functional>

#include <vector>

class QLabel;
class QListWidget;
class QListWidgetItem;
class QStackedWidget;

namespace binguschat::ui {

class AvatarStore;
class Bridge;
class GuildActions;
class GuildPage;
class GuildStore;

// Managing one guild: its settings, channels, roles, members, invites, bans and audit log. Each
// section needs the permission that goes with it.
class GuildSettings : public QDialog {
    Q_OBJECT

public:
    // `own_avatar` gives the account's picture for the user's own member.
    GuildSettings(Bridge& bridge, GuildStore& store, AvatarStore& avatars, std::function<QString()> own_avatar, const QString& origin,
        QWidget* parent);

    [[nodiscard]] const QString& origin() const noexcept;

private:
    void add_page(const QString& name, GuildPage* page);
    void refresh();

    GuildStore& store_;
    QString origin_;
    GuildActions* actions_ = nullptr;

    QLabel* side_name_ = nullptr;
    QLabel* side_origin_ = nullptr;
    QListWidget* sections_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    std::vector<QListWidgetItem*> items_;
    std::vector<GuildPage*> page_list_;
};

} // namespace binguschat::ui
