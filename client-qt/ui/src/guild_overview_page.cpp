// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings_pages.hpp"

#include <QCoreApplication>

#include <array>

namespace binguschat::ui {

namespace {

    struct Mode {
        const char* value;
        const char* name;
        const char* description;
    };

    constexpr std::array<Mode, 3> MODES { {
        { "open", QT_TRANSLATE_NOOP("GuildSettings", "Open"),
            QT_TRANSLATE_NOOP("GuildSettings", "Anyone whose ID server the guild accepts can join.") },
        { "invite_only", QT_TRANSLATE_NOOP("GuildSettings", "Invite only"),
            QT_TRANSLATE_NOOP("GuildSettings", "People need an invite to join.") },
        { "closed", QT_TRANSLATE_NOOP("GuildSettings", "Closed"),
            QT_TRANSLATE_NOOP("GuildSettings", "Nobody new can join, even with an invite.") },
    } };

    int mode_index(const std::string& mode)
    {
        for (std::size_t index = 0; index < MODES.size(); ++index) {
            if (mode == MODES[index].value) {
                return static_cast<int>(index);
            }
        }

        return -1;
    }

} // namespace

void GuildOverview::set_state(const GuildStatePtr& state)
{
    bool fresh = !state_ || !dirty();
    state_ = state;
    emit guild_changed();

    if (fresh) {
        reset();
    } else {
        emit draft_changed();
    }
}

void GuildOverview::set_name(const QString& name)
{
    if (name != name_) {
        name_ = name;
        edited();
    }
}

void GuildOverview::set_mode(int mode)
{
    if (mode != mode_) {
        mode_ = mode;
        edited();
    }
}

bool GuildOverview::dirty() const
{
    return state_ && (name_ != QString::fromStdString(state_->name) || mode_ != mode_index(state_->membership_mode));
}

QVariantList GuildOverview::modes() const
{
    QVariantList list;

    for (const Mode& mode : MODES) {
        list.append(QVariantMap {
            { QStringLiteral("name"), QCoreApplication::translate("GuildSettings", mode.name) },
            { QStringLiteral("description"), QCoreApplication::translate("GuildSettings", mode.description) },
        });
    }

    return list;
}

bool GuildOverview::editable() const
{
    return state_ && state_->permissions.manage_guild;
}

QString GuildOverview::owner() const
{
    if (!state_) {
        return { };
    }

    return state_->owner_member_id ? member_label(state_.get(), state_->owner_member_id) : tr("Nobody yet");
}

QString GuildOverview::address() const
{
    return state_ ? QString::fromStdString(state_->origin) : QString { };
}

void GuildOverview::reset()
{
    if (!state_) {
        return;
    }

    name_ = QString::fromStdString(state_->name);
    mode_ = mode_index(state_->membership_mode);
    emit draft_changed();
}

void GuildOverview::apply()
{
    if (!state_ || !dirty()) {
        return;
    }

    QString name = name_.trimmed();

    if (name.isEmpty()) {
        set_status(tr("The guild needs a name."), true);
        return;
    }

    core::manage::UpdateGuild update;

    if (name != QString::fromStdString(state_->name)) {
        update.name = name.toStdString();
    }

    if (mode_ >= 0 && mode_ != mode_index(state_->membership_mode)) {
        update.membership_mode = MODES.at(static_cast<std::size_t>(mode_)).value;
    }

    save(std::move(update));
}

void GuildOverview::edited()
{
    emit draft_changed();
    set_status({ });
}

} // namespace binguschat::ui
