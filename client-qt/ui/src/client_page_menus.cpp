// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "client_page.hpp"

#include "context_menu.hpp"
#include "guild_rail.hpp"
#include "guild_settings_common.hpp"
#include "guild_store.hpp"
#include "message_model.hpp"
#include "notifications.hpp"
#include "profile_view.hpp"
#include "sidebar_lists.hpp"
#include "voice_store.hpp"

#include <QClipboard>
#include <QGuiApplication>
#include <QWindow>

#include <array>
#include <functional>

namespace binguschat::ui {

namespace {

    // The Notifications submenu: the levels as choices, with what Default means here.
    void add_level_menu(ContextMenu& menu, NotifyLevel current, NotifyLevel inherited, const QString& default_label,
        const std::function<void(NotifyLevel)>& choose)
    {
        auto level_text = [](NotifyLevel level) {
            switch (level) {
            case NotifyLevel::ALL:
                return qtTrId("guild.all_messages");
            case NotifyLevel::MENTIONS:
                return qtTrId("guild.only_mentions");
            case NotifyLevel::NOTHING:
                return qtTrId("guild.nothing");
            case NotifyLevel::DEFAULT:
                break;
            }

            return QString { };
        };

        const std::array<std::pair<NotifyLevel, QString>, 4> choices = { {
            { NotifyLevel::DEFAULT, default_label.arg(level_text(inherited)) },
            { NotifyLevel::ALL, qtTrId("guild.all_messages_menu") },
            { NotifyLevel::MENTIONS, qtTrId("guild.only_mentions_menu") },
            { NotifyLevel::NOTHING, qtTrId("guild.nothing_menu") },
        } };

        menu.begin_submenu(qtTrId("guild.notifications"));

        for (const auto& [level, label] : choices) {
            menu.add(label, [choose, level] { choose(level); }, { .checkable = true, .checked = level == current });

            if (level == NotifyLevel::DEFAULT) {
                menu.add_separator();
            }
        }

        menu.end_submenu();
    }

} // namespace

void ClientPage::popup_guild_menu(const QString& origin, QPoint global_position)
{
    if (origin.isEmpty() || notifications_ == nullptr) {
        return;
    }

    auto* menu = new ContextMenu { this };
    menu->add(qtTrId("guild.guild_settings"), [this, origin] { emit guild_settings_requested(origin); });
    menu->add_separator();
    add_level_menu(*menu, notifications_->guild_level(origin), notifications_->default_level(), qtTrId("guild.default"),
        [this, origin](NotifyLevel level) { notifications_->set_guild_level(origin, level); });

    // The guild always refuses its owner leaving.
    if (const GuildEntry* guild = store_.find(origin); guild == nullptr || !guild->state || !guild->state->self.is_owner) {
        menu->add_separator();
        menu->add(qtTrId("guild.leave_guild"), [this, origin] { emit leave_requested(origin); });
    }

    menu->popup(global_position);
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

    auto* menu = new ContextMenu { this };
    menu->add(qtTrId("guild.open_in_new_tab"), [this, origin = origin_, channel_id] { open_in_new_tab(origin, channel_id); });

    if (notifications_ == nullptr) {
        menu->popup(global_position);
        return;
    }

    // What the guild's setting comes to, which the channel follows by default.
    NotifyLevel guild = notifications_->guild_level(origin_);
    NotifyLevel inherited = guild == NotifyLevel::DEFAULT ? notifications_->default_level() : guild;

    menu->add_separator();
    add_level_menu(*menu, notifications_->channel_level(origin_, channel_id), inherited, qtTrId("guild.like_guild"),
        [this, origin = origin_, channel_id](NotifyLevel level) { notifications_->set_channel_level(origin, channel_id, level); });
    menu->popup(global_position);
}

void ClientPage::show_member_menu(int row, QPoint global_position)
{
    QString member_id = member_model_->index(row, 0).data(MEMBER_ID).toString();

    if (member_id.isEmpty()) {
        return;
    }

    // The guild may change while the menu is open: actions go to the one it was opened for.
    auto* menu = new ContextMenu { this };
    menu->add(qtTrId("guild.view_profile"), [this, origin = origin_, member_id] { open_profile(origin, member_id); });

    menu->add(qtTrId("guild.copy_user_id_menu"), [this, origin = origin_, member_id] {
        const GuildEntry* guild = store_.find(origin);
        const core::Member* member = guild != nullptr ? find_member(guild->state.get(), member_id.toStdString()) : nullptr;

        if (member != nullptr) {
            QGuiApplication::clipboard()->setText(QString::fromStdString(member->subject));
        }
    });

    menu->popup(global_position);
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
    auto* menu = new ContextMenu { this };
    menu->add(qtTrId("guild.view_profile"), [this, origin = origin_, member_id] { open_profile(origin, member_id); });

    // Yourself is not heard back.
    if (member != nullptr && member_id.toStdString() != state->self.id) {
        QString issuer = QString::fromStdString(member->issuer);
        QString subject = QString::fromStdString(member->subject);

        menu->add_separator();
        menu->add_slider(qtTrId("guild.user_volume"), voice_.member_volume(issuer, subject), core::MAX_MEMBER_VOLUME,
            [this, issuer, subject](int percent) { voice_.set_member_volume(issuer, subject, percent); });
    }

    bool moderate = state != nullptr && member != nullptr && state->permissions.moderate_voice && member_id.toStdString() != state->self.id
        && outranks(*state, member_rank(*state, *member));

    if (moderate) {
        bool muted = (flags & VOICE_SERVER_MUTE) != 0;
        menu->add_separator();

        menu->add(muted ? qtTrId("guild.server_unmute") : qtTrId("guild.server_mute"), [this, origin = origin_, channel_id, member_id, muted] {
            quint64 request = bridge_.manage_guild(origin, core::manage::ServerMuteVoice { channel_id.toStdString(), member_id.toStdString(), !muted });
            moderation_requests_.insert(request);
        });

        menu->add(qtTrId("guild.disconnect"), [this, origin = origin_, channel_id, member_id] {
            quint64 request = bridge_.manage_guild(origin, core::manage::DisconnectVoice { channel_id.toStdString(), member_id.toStdString() });
            moderation_requests_.insert(request);
        });
    }

    menu->popup(global_position);
}

void ClientPage::show_profile(const QString& origin, const QString& member_id, QPoint anchor, bool left)
{
    const GuildEntry* guild = store_.find(origin);

    if (guild == nullptr || find_member(guild->state.get(), member_id.toStdString()) == nullptr) {
        return;
    }

    // A second click on the same member closes the card, even when its press already did.
    if (card_ != nullptr && card_member_ == member_id) {
        close_card();
        return;
    }

    if (card_ == nullptr && closed_card_member_ == member_id && card_closed_on_press_ == Popups::instance().presses()) {
        return;
    }

    QString own_picture = member_id.toStdString() == guild->state->self.id ? self_avatar_file_ : QString { };

    // The popup showing the old card goes first, then the card.
    ProfileView* old = card_;
    card_member_ = member_id;
    card_ = new ProfileView { guild->state, member_id, *avatars_, own_picture, nullptr, this };
    card_anchor_ = host_.mapFromGlobal(QPointF { anchor });
    card_left_ = left;

    connect(card_, &ProfileView::profile_requested, this, [this, origin](const QString& id) { open_profile(origin, id); });
    connect(card_, &ProfileView::close_requested, this, &ClientPage::close_card);
    emit card_changed();

    if (old != nullptr) {
        old->deleteLater();
    }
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
        closed_card_member_ = card_member_;
        card_closed_on_press_ = Popups::instance().presses();

        ProfileView* old = card_;
        card_ = nullptr;
        emit card_changed();
        old->deleteLater();
    }
}

} // namespace binguschat::ui
