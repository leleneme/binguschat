// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings_pages.hpp"

#include <QColor>
#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace binguschat::ui {

namespace {

    using Permissions = std::array<const PermissionText*, GuildRoles::PERMISSIONS>;

    const Permissions& all_permissions()
    {
        static const Permissions LIST = [] {
            Permissions list { };
            std::size_t next = 0;

            for (const auto& text : guild_permission_texts()) {
                list.at(next++) = &text;
            }

            for (const auto& text : channel_permission_texts()) {
                list.at(next++) = &text;
            }

            return list;
        }();

        return LIST;
    }

    bool same(const core::GuildPermissions& a, const core::GuildPermissions& b)
    {
        return std::ranges::all_of(all_permissions(), [&](const PermissionText* text) { return a.*text->flag == b.*text->flag; });
    }

} // namespace

void GuildRoles::set_state(const GuildStatePtr& state)
{
    bool fresh = !state_ || !dirty();
    state_ = state;
    moving_ = false;

    if (!created_.empty() && std::ranges::contains(state_->roles, created_, &core::Role::id) && fresh) {
        role_id_ = std::exchange(created_, { });
    }

    if (role() == nullptr) {
        role_id_ = state_->roles.empty() ? std::string { } : state_->roles.front().id;
        fresh = true;
    }

    emit roles_changed();

    if (fresh) {
        load();
    } else {
        edited();
    }
}

QVariantList GuildRoles::roles() const
{
    QVariantList list;

    if (!state_) {
        return list;
    }

    for (const auto& item : state_->roles) {
        list.append(QVariantMap {
            { QStringLiteral("name"), role_label(item) },
            { QStringLiteral("color"), color_name(item.color) },
            { QStringLiteral("manageable"), outranks(*state_, item.position) },
        });
    }

    return list;
}

int GuildRoles::current() const
{
    if (!state_) {
        return -1;
    }

    auto found = std::ranges::find(state_->roles, role_id_, &core::Role::id);
    return found == state_->roles.end() ? -1 : static_cast<int>(found - state_->roles.begin());
}

QString GuildRoles::role_name() const
{
    const core::Role* shown = role();
    return shown == nullptr ? QString { } : role_label(*shown);
}

bool GuildRoles::manageable() const
{
    const core::Role* shown = role();
    return shown != nullptr && outranks(*state_, shown->position);
}

bool GuildRoles::can_rename() const
{
    return manageable() && !role()->is_everyone;
}

bool GuildRoles::can_delete() const
{
    return can_rename();
}

bool GuildRoles::can_move_up() const
{
    if (moving_ || !can_rename()) {
        return false;
    }

    auto custom = static_cast<int>(std::ranges::count_if(state_->roles, [](const core::Role& item) { return !item.is_everyone; }));
    int position = role()->position;
    return position < custom && outranks(*state_, position + 1);
}

bool GuildRoles::can_move_down() const
{
    return !moving_ && can_rename() && role()->position > 1;
}

void GuildRoles::set_name(const QString& name)
{
    if (name != name_) {
        name_ = name;
        edited();
    }
}

QString GuildRoles::color() const
{
    return color_name(color_);
}

void GuildRoles::set_color(const QString& color)
{
    int value = 0;

    if (!color.isEmpty()) {
        QColor chosen = QColor::fromString(color);

        if (!chosen.isValid()) {
            return;
        }

        value = static_cast<int>(chosen.rgb() & 0xFFFFFFU);
    }

    if (value != color_) {
        color_ = value;
        edited();
    }
}

QStringList GuildRoles::colors()
{
    return {
        QStringLiteral("#ef4444"),
        QStringLiteral("#f97316"),
        QStringLiteral("#f59e0b"),
        QStringLiteral("#22c55e"),
        QStringLiteral("#14b8a6"),
        QStringLiteral("#0ea5e9"),
        QStringLiteral("#3b82f6"),
        QStringLiteral("#6366f1"),
        QStringLiteral("#a855f7"),
        QStringLiteral("#ec4899"),
        QStringLiteral("#64748b"),
    };
}

QVariantList GuildRoles::groups() const
{
    const core::Role* shown = role();
    bool can_manage = manageable();

    auto items = [&](std::size_t from, std::size_t to) {
        QVariantList list;

        for (std::size_t index = from; index < to; ++index) {
            const PermissionText& text = *all_permissions().at(index);
            bool has = shown != nullptr && shown->permissions.*text.flag;

            list.append(QVariantMap {
                { QStringLiteral("index"), static_cast<int>(index) },
                { QStringLiteral("name"), QCoreApplication::translate("GuildSettings", text.name) },
                { QStringLiteral("description"), QCoreApplication::translate("GuildSettings", text.description) },
                { QStringLiteral("checked"), checked_.at(index) },

                // A role can only gain permissions you have yourself.
                { QStringLiteral("enabled"), can_manage && (has || state_->permissions.*text.flag) },
            });
        }

        return list;
    };

    std::size_t guild_end = guild_permission_texts().size();
    std::size_t text_end = guild_end + TEXT_CHANNEL_PERMISSIONS;

    return {
        QVariantMap { { QStringLiteral("title"), tr("Guild Permissions") }, { QStringLiteral("note"), QString { } },
            { QStringLiteral("items"), items(0, guild_end) } },
        QVariantMap { { QStringLiteral("title"), tr("Text Channel Permissions") },
            { QStringLiteral("note"), tr("Each channel can allow or deny these for the role.") }, { QStringLiteral("items"), items(guild_end, text_end) } },
        QVariantMap { { QStringLiteral("title"), tr("Voice Channel Permissions") }, { QStringLiteral("note"), QString { } },
            { QStringLiteral("items"), items(text_end, PERMISSIONS) } },
    };
}

bool GuildRoles::dirty() const
{
    const core::Role* shown = role();
    return shown != nullptr && (name_ != QString::fromStdString(shown->name) || color_ != shown->color || !same(checked(), shown->permissions));
}

void GuildRoles::select(int index)
{
    if (!state_ || index < 0 || index >= static_cast<int>(state_->roles.size())) {
        return;
    }

    role_id_ = state_->roles.at(static_cast<std::size_t>(index)).id;
    set_status({ });
    emit roles_changed();
    load();
}

void GuildRoles::set_permission(int index, bool allowed)
{
    if (index >= 0 && index < static_cast<int>(PERMISSIONS)) {
        checked_.at(static_cast<std::size_t>(index)) = allowed;
        edited();
    }
}

void GuildRoles::reset()
{
    load();
}

void GuildRoles::apply()
{
    const core::Role* shown = role();

    if (shown == nullptr || !dirty()) {
        return;
    }

    QString name = name_.trimmed();

    if (name.isEmpty()) {
        set_status(tr("The role needs a name."), true);
        return;
    }

    core::manage::UpdateRole update { .role_id = shown->id, .name = { }, .color = { }, .position = { }, .permissions = { } };

    if (!shown->is_everyone && name != QString::fromStdString(shown->name)) {
        update.name = name.toStdString();
    }

    if (color_ != shown->color) {
        update.color = color_;
    }

    if (!same(checked(), shown->permissions)) {
        update.permissions = checked();
    }

    save(std::move(update));
}

void GuildRoles::create(const QString& name)
{
    QString trimmed = name.trimmed();

    if (trimmed.isEmpty()) {
        return;
    }

    actions_.run(
        core::manage::CreateRole { .name = trimmed.toStdString(), .color = 0, .permissions = { } },
        [this](const core::GuildActionResult& result) {
            if (const auto* made = std::get_if<core::CreatedId>(&result)) {
                created_ = made->id;
            }
        },
        [this](const QString& message) { set_status(message, true); });
}

void GuildRoles::remove()
{
    const core::Role* shown = role();

    if (shown == nullptr) {
        return;
    }

    actions_.run(
        core::manage::DeleteRole { shown->id },
        [this](const core::GuildActionResult&) { set_status(tr("Deleted.")); },
        [this](const QString& message) { set_status(message, true); });
}

void GuildRoles::move(int step)
{
    const core::Role* shown = role();

    if (shown == nullptr) {
        return;
    }

    moving_ = true;
    emit roles_changed();

    actions_.run(
        core::manage::UpdateRole { .role_id = shown->id, .name = { }, .color = { }, .position = shown->position + step, .permissions = { } },
        [](const core::GuildActionResult&) { },
        [this](const QString& message) {
            moving_ = false;
            set_status(message, true);
            emit roles_changed();
        });
}

const core::Role* GuildRoles::role() const
{
    if (!state_) {
        return nullptr;
    }

    auto found = std::ranges::find(state_->roles, role_id_, &core::Role::id);
    return found == state_->roles.end() ? nullptr : &*found;
}

core::GuildPermissions GuildRoles::checked() const
{
    core::GuildPermissions permissions;

    for (std::size_t index = 0; index < PERMISSIONS; ++index) {
        permissions.*all_permissions().at(index)->flag = checked_.at(index);
    }

    return permissions;
}

void GuildRoles::edited()
{
    emit draft_changed();

    if (dirty()) {
        set_status({ });
    }
}

void GuildRoles::load()
{
    const core::Role* shown = role();

    name_ = shown == nullptr ? QString { } : QString::fromStdString(shown->name);
    color_ = shown == nullptr ? 0 : shown->color;

    for (std::size_t index = 0; index < PERMISSIONS; ++index) {
        checked_.at(index) = shown != nullptr && shown->permissions.*all_permissions().at(index)->flag;
    }

    emit draft_changed();
}

} // namespace binguschat::ui
