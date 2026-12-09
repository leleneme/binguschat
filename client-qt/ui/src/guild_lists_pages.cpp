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
        { 1800, QT_TRANSLATE_NOOP("GuildSettings", "30 minutes") },
        { 3600, QT_TRANSLATE_NOOP("GuildSettings", "1 hour") },
        { 6 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "6 hours") },
        { 12 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "12 hours") },
        { 24 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "1 day") },
        { 7 * 24 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "7 days") },
        { 30 * 24 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "30 days") },
    } };

    constexpr int DEFAULT_EXPIRY = 5;
    constexpr int MAX_USES = 1000;

    QString action_text(const std::string& action)
    {
        static const QHash<QString, const char*> TEXTS {
            { QStringLiteral("member.join"), QT_TRANSLATE_NOOP("GuildSettings", "joined") },
            { QStringLiteral("member.leave"), QT_TRANSLATE_NOOP("GuildSettings", "left") },
            { QStringLiteral("member.kick"), QT_TRANSLATE_NOOP("GuildSettings", "kicked") },
            { QStringLiteral("member.ban"), QT_TRANSLATE_NOOP("GuildSettings", "banned") },
            { QStringLiteral("member.unban"), QT_TRANSLATE_NOOP("GuildSettings", "lifted the ban on") },
            { QStringLiteral("member.roles"), QT_TRANSLATE_NOOP("GuildSettings", "changed the roles of") },
            { QStringLiteral("role.create"), QT_TRANSLATE_NOOP("GuildSettings", "created the role") },
            { QStringLiteral("role.update"), QT_TRANSLATE_NOOP("GuildSettings", "changed the role") },
            { QStringLiteral("role.delete"), QT_TRANSLATE_NOOP("GuildSettings", "deleted the role") },
            { QStringLiteral("channel.create"), QT_TRANSLATE_NOOP("GuildSettings", "created the channel") },
            { QStringLiteral("channel.update"), QT_TRANSLATE_NOOP("GuildSettings", "changed the channel") },
            { QStringLiteral("channel.delete"), QT_TRANSLATE_NOOP("GuildSettings", "deleted the channel") },
            { QStringLiteral("channel.override"), QT_TRANSLATE_NOOP("GuildSettings", "changed a role's permissions in") },
            { QStringLiteral("voice.mute"), QT_TRANSLATE_NOOP("GuildSettings", "muted") },
            { QStringLiteral("voice.unmute"), QT_TRANSLATE_NOOP("GuildSettings", "unmuted") },
            { QStringLiteral("voice.disconnect"), QT_TRANSLATE_NOOP("GuildSettings", "disconnected from voice") },
            { QStringLiteral("message.delete"), QT_TRANSLATE_NOOP("GuildSettings", "deleted a message by") },
            { QStringLiteral("guild.update"), QT_TRANSLATE_NOOP("GuildSettings", "changed the guild settings") },
            { QStringLiteral("invite.create"), QT_TRANSLATE_NOOP("GuildSettings", "created an invite") },
            { QStringLiteral("invite.revoke"), QT_TRANSLATE_NOOP("GuildSettings", "revoked an invite") },
        };

        QString key = QString::fromStdString(action);

        // The local operator's commands are recorded under "ctl.".
        if (key.startsWith(QStringLiteral("ctl."))) {
            key = key.mid(4);
        }

        auto found = TEXTS.find(key);
        return found == TEXTS.end() ? QString::fromStdString(action) : QCoreApplication::translate("GuildSettings", found.value());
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
        set_status(tr("Loading…"));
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
        texts << QCoreApplication::translate("GuildSettings", expiry.text);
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
            set_status(invites->empty() ? tr("No invites can be used right now.") : tr("%n usable invite(s).", nullptr, static_cast<int>(invites->size())));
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

    set_status(tr("Creating an invite…"));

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
            set_status(bans->empty() ? tr("Nobody is banned.") : tr("%n ban(s).", nullptr, static_cast<int>(bans->size())));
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
            set_status(rows_.isEmpty() ? tr("Nothing recorded yet.") : QString { });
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
        parts << (entry.target_role_name ? QString::fromStdString(*entry.target_role_name) : tr("a deleted role"));
    }

    if (entry.target_channel_id) {
        parts << (entry.target_channel_name ? QStringLiteral("#") + QString::fromStdString(*entry.target_channel_name) : tr("a deleted channel"));
    }

    return parts.join(QStringLiteral(", "));
}

} // namespace binguschat::ui
