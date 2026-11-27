// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "client_page.hpp"

#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "notifications.hpp"
#include "sidebar_lists.hpp"

#include <QActionGroup>
#include <QListView>
#include <QMenu>

#include <array>
#include <functional>

namespace binguschat::ui {

namespace {

    // The Notifications submenu: the levels as choices, with what Default means here.
    void add_level_menu(QMenu& menu, NotifyLevel current, NotifyLevel inherited, const QString& default_label,
        const std::function<void(NotifyLevel)>& choose)
    {
        QMenu* levels = menu.addMenu(ClientPage::tr("&Notifications"));
        auto* group = new QActionGroup { levels };

        auto level_text = [](NotifyLevel level) {
            switch (level) {
            case NotifyLevel::ALL:
                return ClientPage::tr("All Messages");
            case NotifyLevel::MENTIONS:
                return ClientPage::tr("Only Mentions");
            case NotifyLevel::NOTHING:
                return ClientPage::tr("Nothing");
            case NotifyLevel::DEFAULT:
                break;
            }

            return QString { };
        };

        const std::array<std::pair<NotifyLevel, QString>, 4> choices = { {
            { NotifyLevel::DEFAULT, default_label.arg(level_text(inherited)) },
            { NotifyLevel::ALL, ClientPage::tr("&All Messages") },
            { NotifyLevel::MENTIONS, ClientPage::tr("Only &Mentions") },
            { NotifyLevel::NOTHING, ClientPage::tr("&Nothing") },
        } };

        for (const auto& [level, label] : choices) {
            QAction* action = levels->addAction(label);
            action->setCheckable(true);
            action->setChecked(level == current);
            group->addAction(action);
            QObject::connect(action, &QAction::triggered, levels, [choose, level] { choose(level); });

            if (level == NotifyLevel::DEFAULT) {
                levels->addSeparator();
            }
        }
    }

} // namespace

void ClientPage::show_guild_menu(QPoint position)
{
    QModelIndex index = rail_->indexAt(position);
    QString origin = index.data(GuildRail::ORIGIN).toString();

    if (origin.isEmpty() || notifications_ == nullptr) {
        return;
    }

    QMenu menu { this };
    menu.addAction(tr("Guild &Settings…"), this, [this, origin] { emit guild_settings_requested(origin); });
    menu.addSeparator();
    add_level_menu(menu, notifications_->guild_level(origin), notifications_->default_level(), tr("&Default (%1)"),
        [this, origin](NotifyLevel level) { notifications_->set_guild_level(origin, level); });
    menu.addSeparator();
    menu.addAction(tr("&Leave Guild…"), this, [this, origin] { emit leave_requested(origin); });
    menu.exec(rail_->viewport()->mapToGlobal(position));
}

void ClientPage::show_channel_menu(QPoint position)
{
    QModelIndex index = channels_->indexAt(position);
    QString channel_id = index.data(CHANNEL_ID).toString();

    if (channel_id.isEmpty()) {
        return;
    }

    QMenu menu { this };
    menu.addAction(tr("Open in New &Tab"), this, [this, origin = origin_, channel_id] { open_in_new_tab(origin, channel_id); });

    if (notifications_ == nullptr) {
        menu.exec(channels_->viewport()->mapToGlobal(position));
        return;
    }

    // What the guild's setting comes to, which the channel follows by default.
    NotifyLevel guild = notifications_->guild_level(origin_);
    NotifyLevel inherited = guild == NotifyLevel::DEFAULT ? notifications_->default_level() : guild;

    menu.addSeparator();
    add_level_menu(menu, notifications_->channel_level(origin_, channel_id), inherited, tr("Like the &Guild (%1)"),
        [this, origin = origin_, channel_id](NotifyLevel level) { notifications_->set_channel_level(origin, channel_id, level); });
    menu.exec(channels_->viewport()->mapToGlobal(position));
}

} // namespace binguschat::ui
