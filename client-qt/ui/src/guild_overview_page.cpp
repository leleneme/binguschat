// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings_pages.hpp"

#include "avatar.hpp"
#include "context_menu.hpp"
#include "quick.hpp"
#include "settings_dialog.hpp"

#include <QCoreApplication>
#include <QWindow>

#include <algorithm>
#include <array>
#include <utility>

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

GuildOverview::GuildOverview(GuildActions& actions, AvatarStore& avatars, QObject* parent)
    : GuildSection { actions, parent }
    , avatars_ { avatars }
{
    connect(&avatars_, &AvatarStore::guild_changed, this, [this](const QString& origin) {
        if (origin == actions_.origin()) {
            emit guild_changed();
        }
    });
}

GuildOverview::~GuildOverview()
{
    if (!crop_source_.isEmpty()) {
        release_image(crop_source_);
    }
}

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

QString GuildOverview::picture() const
{
    if (!state_) {
        return { };
    }

    QString file = avatars_.guild_file(actions_.origin(), state_->icon_hash ? QString::fromStdString(*state_->icon_hash) : QString { });
    return avatar_url(file, QString::fromStdString(state_->name), QString::fromStdString(state_->guild_id));
}

bool GuildOverview::has_picture() const
{
    return state_ && state_->icon_hash;
}

void GuildOverview::choose_picture()
{
    if (busy()) {
        return;
    }

    FileRequest::Options options { .title = tr("Choose Guild Picture"), .filters = { tr("Pictures (*.png *.jpg *.jpeg *.webp)") }, .window = window_ };

    FileRequest::ask(this, options, [this](const QStringList& paths) {
        auto image = read_avatar(paths.front());

        if (!image) {
            set_status(image.error(), true);
            return;
        }

        // The user picks the square in the window; Cancel leaves the picture as it was.
        cancel_crop();
        crop_image_ = std::move(*image);
        crop_source_ = hold_image(crop_image_);
        emit crop_changed();
    });
}

void GuildOverview::apply_crop(QRectF square)
{
    if (crop_image_.isNull()) {
        return;
    }

    // Kept a whole square inside the picture, whatever rounding did.
    QRect area = square.toAlignedRect();
    int side = std::min({ area.width(), area.height(), crop_image_.width(), crop_image_.height() });
    side = std::max(1, side);
    area = { std::clamp(area.left(), 0, crop_image_.width() - side), std::clamp(area.top(), 0, crop_image_.height() - side), side, side };

    QImage cropped = crop_image_.copy(area);
    cancel_crop();

    if (busy() || !editable()) {
        return;
    }

    auto prepared = encode_avatar(std::move(cropped));

    if (!prepared) {
        set_status(prepared.error(), true);
        return;
    }

    save(core::manage::SetGuildIcon { prepared->image.toStdString(), prepared->content_type.toStdString() });
}

void GuildOverview::cancel_crop()
{
    if (crop_source_.isEmpty()) {
        return;
    }

    release_image(crop_source_);
    crop_source_.clear();
    crop_image_ = { };
    emit crop_changed();
}

void GuildOverview::remove_picture()
{
    if (!busy() && editable() && has_picture()) {
        save(core::manage::RemoveGuildIcon { });
    }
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
