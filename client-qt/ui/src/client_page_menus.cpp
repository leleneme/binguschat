// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "client_page.hpp"

#include "guild_rail.hpp"
#include "guild_settings_common.hpp"
#include "guild_store.hpp"
#include "notifications.hpp"
#include "profile_card.hpp"
#include "profile_window.hpp"
#include "sidebar_lists.hpp"

#include <QActionGroup>
#include <QClipboard>
#include <QGuiApplication>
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
    popup_guild_menu(index.data(GuildRail::ORIGIN).toString(), rail_->viewport()->mapToGlobal(position));
}

void ClientPage::popup_guild_menu(const QString& origin, QPoint global_position)
{
    if (origin.isEmpty() || notifications_ == nullptr) {
        return;
    }

    QMenu menu { this };
    menu.addAction(tr("Guild &Settings…"), this, [this, origin] { emit guild_settings_requested(origin); });
    menu.addSeparator();
    add_level_menu(menu, notifications_->guild_level(origin), notifications_->default_level(), tr("&Default (%1)"),
        [this, origin](NotifyLevel level) { notifications_->set_guild_level(origin, level); });

    // The guild always refuses its owner leaving.
    if (const GuildEntry* guild = store_.find(origin); guild == nullptr || !guild->state || !guild->state->self.is_owner) {
        menu.addSeparator();
        menu.addAction(tr("&Leave Guild…"), this, [this, origin] { emit leave_requested(origin); });
    }

    menu.exec(global_position);
}

void ClientPage::show_channel_menu(QPoint position)
{
    QModelIndex index = channels_->indexAt(position);
    QString channel_id = index.data(CHANNEL_ID).toString();
    int kind = index.data(CHANNEL_KIND).toInt();

    if (kind == VOICE_MEMBER) {
        show_voice_member_menu(index, channels_->viewport()->mapToGlobal(position));
        return;
    }

    if (channel_id.isEmpty() || kind != TEXT_CHANNEL) {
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

void ClientPage::show_member_menu(QPoint position)
{
    QModelIndex index = members_->indexAt(position);
    QString member_id = index.data(MEMBER_ID).toString();

    if (member_id.isEmpty()) {
        return;
    }

    // The guild may change while the menu is open: actions go to the one it was opened for.
    QMenu menu { this };
    menu.addAction(tr("View &Profile"), this, [this, origin = origin_, member_id] { open_profile(origin, member_id); });

    menu.addAction(tr("&Copy User ID"), this, [this, origin = origin_, member_id] {
        const GuildEntry* guild = store_.find(origin);
        const core::Member* member = guild != nullptr && guild->state ? find_member(*guild->state, member_id.toStdString()) : nullptr;

        if (member != nullptr) {
            QGuiApplication::clipboard()->setText(QString::fromStdString(member->subject));
        }
    });

    menu.exec(members_->viewport()->mapToGlobal(position));
}

void ClientPage::show_voice_member_menu(const QModelIndex& index, QPoint global_position)
{
    QString member_id = index.data(MEMBER_ID).toString();
    QString channel_id = index.data(CHANNEL_ID).toString();
    int flags = index.data(VOICE_FLAGS).toInt();

    const GuildEntry* guild = store_.find(origin_);
    const core::GuildState* state = guild != nullptr ? guild->state.get() : nullptr;
    const core::Member* member = state != nullptr ? find_member(*state, member_id.toStdString()) : nullptr;

    // The guild may change while the menu is open: actions go to the one it was opened for.
    QMenu menu { this };
    menu.addAction(tr("View &Profile"), this, [this, origin = origin_, member_id] { open_profile(origin, member_id); });

    bool moderate = state != nullptr && member != nullptr && state->permissions.moderate_voice && member_id.toStdString() != state->self.id
        && outranks(*state, member_rank(*state, *member));

    if (moderate) {
        bool muted = (flags & VOICE_SERVER_MUTE) != 0;
        menu.addSeparator();

        menu.addAction(muted ? tr("Server &Unmute") : tr("Server &Mute"), this, [this, origin = origin_, channel_id, member_id, muted] {
            quint64 request = bridge_.manage_guild(origin, core::manage::ServerMuteVoice { channel_id.toStdString(), member_id.toStdString(), !muted });
            moderation_requests_.insert(request);
        });

        menu.addAction(tr("&Disconnect"), this, [this, origin = origin_, channel_id, member_id] {
            quint64 request = bridge_.manage_guild(origin, core::manage::DisconnectVoice { channel_id.toStdString(), member_id.toStdString() });
            moderation_requests_.insert(request);
        });
    }

    menu.exec(global_position);
}

void ClientPage::show_profile(const QString& origin, const QString& member_id, QPoint anchor, bool left)
{
    const GuildEntry* guild = store_.find(origin);

    if (guild == nullptr || !guild->state || find_member(*guild->state, member_id.toStdString()) == nullptr) {
        return;
    }

    QString own_picture = member_id.toStdString() == guild->state->self.id ? self_avatar_file_ : QString { };

    auto* card = new ProfileCard { guild->state, member_id, *avatars_, own_picture, this };
    connect(card, &ProfileCard::profile_requested, this, [this, origin](const QString& id) { open_profile(origin, id); });
    card->popup(anchor, left);
}

void ClientPage::open_profile(const QString& origin, const QString& member_id)
{
    const GuildEntry* guild = store_.find(origin);

    if (guild == nullptr || !guild->state || find_member(*guild->state, member_id.toStdString()) == nullptr) {
        return;
    }

    QString key = origin + QLatin1Char('\n') + member_id;

    if (QWidget* open = profile_windows_.value(key)) {
        open->show();
        open->raise();
        open->activateWindow();
        return;
    }

    QString own_picture = member_id.toStdString() == guild->state->self.id ? self_avatar_file_ : QString { };

    auto* window = new ProfileWindow { bridge_, guild->state, member_id, *avatars_, own_picture, this };
    profile_windows_.insert(key, window);
    window->show();
}

} // namespace binguschat::ui
