// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "avatar.hpp"
#include "guild_settings_pages.hpp"
#include "message_model.hpp"
#include "quick.hpp"

#include <QDateTime>
#include <QLocale>

#include <algorithm>

namespace binguschat::ui {

GuildMembers::GuildMembers(GuildActions& actions, AvatarStore& avatars, std::function<QString()> own_avatar, QObject* parent)
    : GuildSection { actions, parent }
    , avatars_ { avatars }
    , own_avatar_ { std::move(own_avatar) }
{
    // Pictures arrive after the rows that asked for them were shown.
    connect(&avatars_, &AvatarStore::changed, this, [this] {
        emit members_changed();
        emit member_changed();
    });
}

void GuildMembers::set_state(const GuildStatePtr& state)
{
    state_ = state;
    fill();
}

void GuildMembers::set_filter(const QString& filter)
{
    if (filter != filter_) {
        filter_ = filter;
        fill();
    }
}

QVariantList GuildMembers::members() const
{
    QVariantList list;

    for (const core::Member* item : shown_) {
        list.append(QVariantMap {
            { QStringLiteral("name"), ui::member_name(*item) },
            { QStringLiteral("username"), item->username ? QStringLiteral("@") + QString::fromStdString(*item->username) : QString { } },
            { QStringLiteral("avatar"), avatar(*item) },
            { QStringLiteral("color"), color_name(top_color(*item)) },
        });
    }

    return list;
}

int GuildMembers::current() const
{
    auto found = std::ranges::find(shown_, member_id_, [](const core::Member* item) -> const std::string& { return item->id; });
    return found == shown_.end() ? -1 : static_cast<int>(found - shown_.begin());
}

bool GuildMembers::partial() const
{
    return state_ && !state_->members_complete;
}

QString GuildMembers::member_name() const
{
    const core::Member* shown = member();
    return shown == nullptr ? QString { } : ui::member_name(*shown);
}

QString GuildMembers::member_avatar() const
{
    const core::Member* shown = member();
    return shown == nullptr ? QString { } : avatar(*shown);
}

QString GuildMembers::member_details() const
{
    const core::Member* shown = member();

    if (shown == nullptr) {
        return { };
    }

    QStringList details;

    if (shown->username) {
        details << QStringLiteral("@") + QString::fromStdString(*shown->username);
    }

    if (shown->is_owner) {
        details << qtTrId("guild_members.owner");
    }

    if (shown->joined_at) {
        auto joined = QDateTime::fromMSecsSinceEpoch(shown->joined_at->time_since_epoch().count());
        details << qtTrId("guild_members.joined").arg(QLocale { }.toString(joined.date(), QLocale::ShortFormat));
    }

    return details.join(QStringLiteral(" · "));
}

QVariantList GuildMembers::member_roles() const
{
    QVariantList list;
    const core::Member* shown = member();

    if (shown == nullptr) {
        return list;
    }

    bool manage = state_->permissions.manage_roles && reachable(*shown) && pending_ == 0;

    for (const auto& role : state_->roles) {
        if (role.is_everyone) {
            continue;
        }

        list.append(QVariantMap {
            { QStringLiteral("name"), role_label(role) },
            { QStringLiteral("color"), color_name(role.color) },
            { QStringLiteral("given"), std::ranges::contains(shown->role_ids, role.id) },
            { QStringLiteral("changeable"), manage && outranks(*state_, role.position) },
        });
    }

    return list;
}

QString GuildMembers::roles_note() const
{
    const core::Member* shown = member();

    if (shown == nullptr) {
        return { };
    }

    if (!state_->permissions.manage_roles) {
        return qtTrId("guild_members.giving_roles_needs_manage");
    }

    if (!reachable(*shown)) {
        return qtTrId("guild_members.highest_role_at_above");
    }

    if (!state_->self.is_owner) {
        return qtTrId("guild_members.roles_at_above_highest");
    }

    return { };
}

bool GuildMembers::can_kick() const
{
    const core::Member* shown = member();
    return shown != nullptr && state_->permissions.kick_members && can_act_on(*shown);
}

bool GuildMembers::can_ban() const
{
    const core::Member* shown = member();
    return shown != nullptr && state_->permissions.ban_members && can_act_on(*shown);
}

QString GuildMembers::kick_tip() const
{
    const core::Member* shown = member();

    if (shown == nullptr || !state_->permissions.kick_members) {
        return qtTrId("guild_members.needs_kick_members_permission");
    }

    if (shown->id == state_->self.id) {
        return qtTrId("guild_members.leave_use_leave_guild");
    }

    return shown->is_owner ? qtTrId("guild_members.owner_cannot_kicked") : qtTrId("guild_members.highest_role_at_above");
}

QString GuildMembers::ban_tip() const
{
    const core::Member* shown = member();

    if (shown == nullptr || !state_->permissions.ban_members) {
        return qtTrId("guild_members.needs_ban_members_permission");
    }

    if (shown->id == state_->self.id) {
        return qtTrId("guild_members.you_cannot_ban_yourself");
    }

    return shown->is_owner ? qtTrId("guild_members.owner_cannot_banned") : qtTrId("guild_members.highest_role_at_above");
}

void GuildMembers::select(int index)
{
    if (index < 0 || index >= static_cast<int>(shown_.size())) {
        return;
    }

    member_id_ = shown_.at(static_cast<std::size_t>(index))->id;
    set_status({ });
    emit members_changed();
    emit member_changed();
}

void GuildMembers::set_role(int index, bool given)
{
    const core::Member* shown = member();

    if (shown == nullptr) {
        return;
    }

    std::vector<std::string> role_ids;
    QString name;
    int row = 0;

    for (const auto& role : state_->roles) {
        if (role.is_everyone) {
            continue;
        }

        bool has = std::ranges::contains(shown->role_ids, role.id);

        if (row == index) {
            has = given;
            name = role_label(role);
        }

        if (has) {
            role_ids.push_back(role.id);
        }

        ++row;
    }

    if (name.isEmpty()) {
        return;
    }

    ++pending_;
    set_status(given ? qtTrId("guild_members.giving").arg(name) : qtTrId("guild_members.taking").arg(name));
    emit member_changed();

    actions_.run(
        core::manage::SetMemberRoles { shown->id, std::move(role_ids) },
        [this](const core::GuildActionResult&) {
            --pending_;
            set_status({ });
            emit member_changed();
        },
        [this](const QString& message) {
            --pending_;
            set_status(message, true);
            emit member_changed();
        });
}

void GuildMembers::kick()
{
    const core::Member* shown = member();

    if (shown == nullptr) {
        return;
    }

    QString name = ui::member_name(*shown);
    set_status(qtTrId("guild_members.kicking").arg(name));

    actions_.run(
        core::manage::KickMember { shown->id },
        [this, name](const core::GuildActionResult&) { set_status(qtTrId("guild_members.kicked").arg(name)); },
        [this](const QString& message) { set_status(message, true); });
}

void GuildMembers::ban(const QString& reason)
{
    const core::Member* shown = member();

    if (shown == nullptr) {
        return;
    }

    QString name = ui::member_name(*shown);
    QString trimmed = reason.trimmed();
    set_status(qtTrId("guild_members.banning").arg(name));

    actions_.run(
        core::manage::BanMember { shown->id, trimmed.isEmpty() ? std::nullopt : std::optional { trimmed.toStdString() } },
        [this, name](const core::GuildActionResult&) { set_status(qtTrId("guild_members.banned").arg(name)); },
        [this](const QString& message) { set_status(message, true); });
}

const core::Member* GuildMembers::member() const
{
    return find_member(state_.get(), member_id_);
}

QString GuildMembers::avatar(const core::Member& member) const
{
    QString id = QString::fromStdString(member.id);
    QString file = state_ && member.id == state_->self.id ? own_avatar_() : QString { };

    if (file.isEmpty() && member.avatar) {
        file = avatars_.file(QString::fromStdString(member.issuer), QString::fromStdString(*member.avatar));
    }

    return avatar_url(file, ui::member_name(member), id);
}

bool GuildMembers::can_act_on(const core::Member& target) const
{
    return target.id != state_->self.id && !target.is_owner && outranks(*state_, member_rank(*state_, target));
}

bool GuildMembers::reachable(const core::Member& target) const
{
    // Your own roles too, as long as each is below your highest.
    return target.id == state_->self.id || can_act_on(target);
}

int GuildMembers::top_color(const core::Member& member) const
{
    for (const auto& role : state_->roles) {
        if (!role.is_everyone && role.color != 0 && std::ranges::contains(member.role_ids, role.id)) {
            return role.color;
        }
    }

    return 0;
}

void GuildMembers::fill()
{
    shown_.clear();

    if (state_) {
        for (const auto& item : state_->members) {
            QString search = ui::member_name(item) + QLatin1Char(' ') + QString::fromStdString(item.username.value_or(""));

            if (search.contains(filter_, Qt::CaseInsensitive)) {
                shown_.push_back(&item);
            }
        }
    }

    std::ranges::sort(shown_, [](const core::Member* a, const core::Member* b) {
        return ui::member_name(*a).compare(ui::member_name(*b), Qt::CaseInsensitive) < 0;
    });

    if (member() == nullptr || current() < 0) {
        member_id_ = shown_.empty() ? std::string { } : shown_.front()->id;
    }

    emit members_changed();
    emit member_changed();
}

} // namespace binguschat::ui
