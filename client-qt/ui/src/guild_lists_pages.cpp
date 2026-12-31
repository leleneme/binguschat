// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings_pages.hpp"
#include "settings_common.hpp"

#include <QCoreApplication>
#include <QDateTime>

#include <array>
#include <chrono>

namespace binguschat::ui {

namespace {

    QString when(core::WallTime time)
    {
        return date_text(QDateTime::fromMSecsSinceEpoch(time.time_since_epoch().count()));
    }

    struct Expiry {
        int seconds;
        const char* text;
    };

    constexpr std::array<Expiry, 7> EXPIRIES { {
        { 1800, QT_TRID_NOOP("guild_invites.expiry_30_minutes") },
        { 3600, QT_TRID_NOOP("guild_invites.expiry_1_hour") },
        { 6 * 3600, QT_TRID_NOOP("guild_invites.expiry_6_hours") },
        { 12 * 3600, QT_TRID_NOOP("guild_invites.expiry_12_hours") },
        { 24 * 3600, QT_TRID_NOOP("guild_invites.expiry_1_day") },
        { 7 * 24 * 3600, QT_TRID_NOOP("guild_invites.expiry_7_days") },
        { 30 * 24 * 3600, QT_TRID_NOOP("guild_invites.expiry_30_days") },
    } };

    constexpr int DEFAULT_EXPIRY = 5;
    constexpr int MAX_USES = 1000;

    QString action_text(const std::string& action)
    {
        static const QHash<QString, const char*> TEXTS {
            { QStringLiteral("member.join"), QT_TRID_NOOP("guild_audit.action_joined") },
            { QStringLiteral("member.leave"), QT_TRID_NOOP("guild_audit.action_left") },
            { QStringLiteral("member.kick"), QT_TRID_NOOP("guild_audit.action_kicked") },
            { QStringLiteral("member.ban"), QT_TRID_NOOP("guild_audit.action_banned") },
            { QStringLiteral("member.unban"), QT_TRID_NOOP("guild_audit.action_lifted_ban_on") },
            { QStringLiteral("member.roles"), QT_TRID_NOOP("guild_audit.action_changed_roles") },
            { QStringLiteral("role.create"), QT_TRID_NOOP("guild_audit.action_created_role") },
            { QStringLiteral("role.update"), QT_TRID_NOOP("guild_audit.action_changed_role") },
            { QStringLiteral("role.delete"), QT_TRID_NOOP("guild_audit.action_deleted_role") },
            { QStringLiteral("channel.create"), QT_TRID_NOOP("guild_audit.action_created_channel") },
            { QStringLiteral("channel.update"), QT_TRID_NOOP("guild_audit.action_changed_channel") },
            { QStringLiteral("channel.delete"), QT_TRID_NOOP("guild_audit.action_deleted_channel") },
            { QStringLiteral("channel.override"), QT_TRID_NOOP("guild_audit.action_changed_role_permissions_in") },
            { QStringLiteral("voice.mute"), QT_TRID_NOOP("guild_audit.action_muted") },
            { QStringLiteral("voice.unmute"), QT_TRID_NOOP("guild_audit.action_unmuted") },
            { QStringLiteral("voice.disconnect"), QT_TRID_NOOP("guild_audit.action_disconnected_from_voice") },
            { QStringLiteral("message.delete"), QT_TRID_NOOP("guild_audit.action_deleted_message_by") },
            { QStringLiteral("guild.update"), QT_TRID_NOOP("guild_audit.action_changed_guild_settings") },
            { QStringLiteral("invite.create"), QT_TRID_NOOP("guild_audit.action_created_invite") },
            { QStringLiteral("invite.revoke"), QT_TRID_NOOP("guild_audit.action_revoked_invite") },
        };

        QString key = QString::fromStdString(action);

        // The local operator's commands are recorded under "ctl.".
        if (key.startsWith(QStringLiteral("ctl."))) {
            key = key.mid(4);
        }

        auto found = TEXTS.find(key);
        return found == TEXTS.end() ? QString::fromStdString(action) : qtTrId(found.value());
    }

} // namespace

void GuildList::shown()
{
    refresh();
}

void GuildList::select(int index)
{
    if (index >= -1 && index < rows_.size() && index != current_) {
        current_ = index;
        emit rows_changed();
    }
}

void GuildList::set_rows(QVariantList rows)
{
    QString chosen = current_id();
    rows_ = std::move(rows);
    current_ = -1;

    for (qsizetype index = 0; index < rows_.size(); ++index) {
        if (!chosen.isEmpty() && rows_.at(index).toMap().value(QStringLiteral("id")).toString() == chosen) {
            current_ = static_cast<int>(index);
        }
    }

    emit rows_changed();
}

void GuildList::set_loading(bool loading)
{
    if (loading != loading_) {
        loading_ = loading;
        emit rows_changed();
    }

    if (loading) {
        set_status(qtTrId("guild_settings.loading_list"));
    }
}

QString GuildList::current_id() const
{
    return current_ >= 0 && current_ < rows_.size() ? rows_.at(current_).toMap().value(QStringLiteral("id")).toString() : QString { };
}

QStringList GuildInvites::expiries()
{
    QStringList texts;

    for (const Expiry& expiry : EXPIRIES) {
        texts << qtTrId(expiry.text);
    }

    return texts;
}

int GuildInvites::default_expiry()
{
    return DEFAULT_EXPIRY;
}

void GuildInvites::refresh()
{
    set_loading(true);

    actions_.run(
        core::manage::ListInvites { },
        [this](const core::GuildActionResult& result) {
            set_loading(false);
            const auto* invites = std::get_if<std::vector<core::Invite>>(&result);

            if (invites == nullptr) {
                return;
            }

            QVariantList rows;

            for (const auto& invite : *invites) {
                rows.append(QVariantMap {
                    { QStringLiteral("id"), QString::fromStdString(invite.id) },
                    { QStringLiteral("by"), member_label(state_.get(), invite.created_by_member_id) },
                    { QStringLiteral("uses"), QString::number(invite.remaining_uses) },
                    { QStringLiteral("expires"), when(invite.expires_at) },
                    { QStringLiteral("created"), when(invite.created_at) },
                });
            }

            set_rows(std::move(rows));
            set_status(invites->empty() ? qtTrId("guild_invites.none") : qtTrId("guild_invites.usable_invites", static_cast<int>(invites->size())));
        },
        [this](const QString& message) {
            set_loading(false);
            set_status(message, true);
        });
}

void GuildInvites::create(int uses, int expiry)
{
    if (uses < 1 || uses > MAX_USES || expiry < 0 || expiry >= static_cast<int>(EXPIRIES.size())) {
        return;
    }

    set_status(qtTrId("guild_invites.creating_invite"));

    actions_.run(
        core::manage::CreateInvite { .max_uses = uses, .expires_in = std::chrono::seconds { EXPIRIES.at(static_cast<std::size_t>(expiry)).seconds } },
        [this](const core::GuildActionResult& result) {
            if (const auto* made = std::get_if<core::CreatedInvite>(&result)) {
                emit created(actions_.origin(), QString::fromStdString(made->code));
            }

            refresh();
        },
        [this](const QString& message) { set_status(message, true); });
}

void GuildInvites::revoke()
{
    QString id = current_id();

    if (id.isEmpty()) {
        return;
    }

    actions_.run(
        core::manage::RevokeInvite { id.toStdString() },
        [this](const core::GuildActionResult&) { refresh(); },
        [this](const QString& message) { set_status(message, true); });
}

void GuildBans::refresh()
{
    set_loading(true);

    actions_.run(
        core::manage::ListBans { },
        [this](const core::GuildActionResult& result) {
            set_loading(false);
            const auto* bans = std::get_if<std::vector<core::Ban>>(&result);

            if (bans == nullptr) {
                return;
            }

            QVariantList rows;

            for (const auto& ban : *bans) {
                auto name = ban.display_name ? ban.display_name : ban.username;

                rows.append(QVariantMap {
                    { QStringLiteral("id"), QString::fromStdString(ban.member_id) },
                    { QStringLiteral("member"), member_label(nullptr, ban.member_id, name) },
                    { QStringLiteral("reason"), QString::fromStdString(ban.reason.value_or("")) },
                    { QStringLiteral("by"), member_label(state_.get(), ban.created_by_member_id) },
                    { QStringLiteral("date"), when(ban.created_at) },
                });
            }

            set_rows(std::move(rows));
            set_status(bans->empty() ? qtTrId("guild_bans.none") : qtTrId("guild_bans.count", static_cast<int>(bans->size())));
        },
        [this](const QString& message) {
            set_loading(false);
            set_status(message, true);
        });
}

void GuildBans::unban()
{
    QString id = current_id();

    if (id.isEmpty()) {
        return;
    }

    actions_.run(
        core::manage::UnbanMember { id.toStdString() },
        [this](const core::GuildActionResult&) { refresh(); },
        [this](const QString& message) { set_status(message, true); });
}

void GuildAudit::refresh()
{
    fetch(true);
}

void GuildAudit::load_older()
{
    fetch(false);
}

void GuildAudit::fetch(bool fresh)
{
    std::optional<std::string> before;

    if (!fresh && !rows_.isEmpty()) {
        before = rows_.constLast().toMap().value(QStringLiteral("id")).toString().toStdString();
    }

    more_ = false;
    set_loading(true);

    actions_.run(
        core::manage::ListAudit { before },
        [this, fresh](const core::GuildActionResult& result) {
            set_loading(false);
            const auto* page = std::get_if<core::AuditPage>(&result);

            if (page == nullptr) {
                return;
            }

            QVariantList rows = fresh ? QVariantList { } : rows_;

            for (const auto& entry : page->entries) {
                rows.append(QVariantMap {
                    { QStringLiteral("id"), QString::fromStdString(entry.id) },
                    { QStringLiteral("date"), when(entry.created_at) },
                    { QStringLiteral("member"), member_label(state_.get(), entry.actor_member_id, entry.actor_name) },
                    { QStringLiteral("action"), action_text(entry.action) },
                    { QStringLiteral("target"), target_text(entry) },
                });
            }

            more_ = page->more;
            set_rows(std::move(rows));
            set_status(rows_.isEmpty() ? qtTrId("guild_audit.none") : QString { });
        },
        [this](const QString& message) {
            set_loading(false);
            set_status(message, true);
        });
}

QString GuildAudit::target_text(const core::AuditEntry& entry) const
{
    QStringList parts;

    if (entry.target_member_id && entry.target_member_id != entry.actor_member_id) {
        parts << member_label(state_.get(), entry.target_member_id, entry.target_member_name);
    }

    if (entry.target_role_id) {
        parts << (entry.target_role_name ? QString::fromStdString(*entry.target_role_name) : qtTrId("guild_audit.a_deleted_role"));
    }

    if (entry.target_channel_id) {
        parts << (entry.target_channel_name ? QStringLiteral("#") + QString::fromStdString(*entry.target_channel_name) : qtTrId("guild_audit.a_deleted_channel"));
    }

    return parts.join(QStringLiteral(", "));
}

} // namespace binguschat::ui
