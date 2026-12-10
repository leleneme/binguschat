// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "client_page.hpp"

#include "guild_rail.hpp"
#include "guild_settings_common.hpp"
#include "guild_store.hpp"
#include "message_model.hpp"
#include "notifications.hpp"
#include "profile_view.hpp"
#include "sidebar_lists.hpp"

#include <QActionGroup>
#include <QClipboard>
#include <QGuiApplication>
#include <QMenu>
#include <QWindow>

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

void ClientPage::popup_guild_menu(const QString& origin, QPoint global_position)
{
    if (origin.isEmpty() || notifications_ == nullptr) {
        return;
    }

    QMenu menu;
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

void ClientPage::show_channel_menu(int row, QPoint global_position)
{
    QModelIndex index = channel_model_->index(row, 0);
    QString channel_id = index.data(CHANNEL_ID).toString();
    int kind = index.data(CHANNEL_KIND).toInt();

    if (kind == VOICE_MEMBER) {
        show_voice_member_menu(index, global_position);
        return;
    }

    if (channel_id.isEmpty() || kind != TEXT_CHANNEL) {
        return;
    }

    QMenu menu;
    menu.addAction(tr("Open in New &Tab"), this, [this, origin = origin_, channel_id] { open_in_new_tab(origin, channel_id); });

    if (notifications_ == nullptr) {
        menu.exec(global_position);
        return;
    }

    // What the guild's setting comes to, which the channel follows by default.
    NotifyLevel guild = notifications_->guild_level(origin_);
    NotifyLevel inherited = guild == NotifyLevel::DEFAULT ? notifications_->default_level() : guild;

    menu.addSeparator();
    add_level_menu(menu, notifications_->channel_level(origin_, channel_id), inherited, tr("Like the &Guild (%1)"),
        [this, origin = origin_, channel_id](NotifyLevel level) { notifications_->set_channel_level(origin, channel_id, level); });
    menu.exec(global_position);
}

void ClientPage::show_member_menu(int row, QPoint global_position)
{
    QString member_id = member_model_->index(row, 0).data(MEMBER_ID).toString();

    if (member_id.isEmpty()) {
        return;
    }

    // The guild may change while the menu is open: actions go to the one it was opened for.
    QMenu menu;
    menu.addAction(tr("View &Profile"), this, [this, origin = origin_, member_id] { open_profile(origin, member_id); });

    menu.addAction(tr("&Copy User ID"), this, [this, origin = origin_, member_id] {
        const GuildEntry* guild = store_.find(origin);
        const core::Member* member = guild != nullptr ? find_member(guild->state.get(), member_id.toStdString()) : nullptr;

        if (member != nullptr) {
            QGuiApplication::clipboard()->setText(QString::fromStdString(member->subject));
        }
    });

    menu.exec(global_position);
}

void ClientPage::show_voice_member_menu(const QModelIndex& index, QPoint global_position)
{
    QString member_id = index.data(MEMBER_ID).toString();
    QString channel_id = index.data(CHANNEL_ID).toString();
    int flags = index.data(VOICE_FLAGS).toInt();

    const GuildEntry* guild = store_.find(origin_);
    const core::GuildState* state = guild != nullptr ? guild->state.get() : nullptr;
    const core::Member* member = find_member(state, member_id.toStdString());

    // The guild may change while the menu is open: actions go to the one it was opened for.
    QMenu menu;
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

    if (guild == nullptr || find_member(guild->state.get(), member_id.toStdString()) == nullptr) {
        return;
    }

    QString own_picture = member_id.toStdString() == guild->state->self.id ? self_avatar_file_ : QString { };

    delete card_;
    card_ = new ProfileView { guild->state, member_id, *avatars_, own_picture, nullptr, this };
    card_anchor_ = host_.mapFromGlobal(QPointF { anchor });
    card_left_ = left;

    connect(card_, &ProfileView::profile_requested, this, [this, origin](const QString& id) { open_profile(origin, id); });
    connect(card_, &ProfileView::close_requested, this, &ClientPage::close_card);
    emit card_changed();
}

void ClientPage::open_profile(const QString& origin, const QString& member_id)
{
    const GuildEntry* guild = store_.find(origin);

    if (guild == nullptr || find_member(guild->state.get(), member_id.toStdString()) == nullptr) {
        return;
    }

    QString key = origin + QLatin1Char('\n') + member_id;

    if (ProfileWindow* open = profile_windows_.value(key)) {
        open->show();
        open->raise();
        open->requestActivate();
        return;
    }

    QString own_picture = member_id.toStdString() == guild->state->self.id ? self_avatar_file_ : QString { };

    auto* window = new ProfileWindow { bridge_, guild->state, member_id, *avatars_, own_picture };
    profile_windows_.insert(key, window);
    window->show();
}

ProfileView* ClientPage::card() const
{
    return card_;
}

void ClientPage::close_card()
{
    if (card_ != nullptr) {
        card_->deleteLater();
        card_ = nullptr;
        emit card_changed();
    }
}

} // namespace binguschat::ui
