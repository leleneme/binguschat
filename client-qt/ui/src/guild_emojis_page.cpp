// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings_pages.hpp"

#include "avatar.hpp"
#include "context_menu.hpp"
#include "message_model.hpp"
#include "quick.hpp"

#include <QFile>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QUrl>

#include <utility>

namespace binguschat::ui {

namespace {

    constexpr qint64 MAX_IMAGE_BYTES = 1024 * 1024;

    bool valid_name(const QString& name)
    {
        static const QRegularExpression PATTERN { QStringLiteral("^[A-Za-z0-9_]{2,32}$") };
        return PATTERN.match(name).hasMatch();
    }

} // namespace

GuildEmojis::GuildEmojis(GuildActions& actions, AvatarStore& avatars, std::function<QString()> own_avatar, QObject* parent)
    : GuildSection { actions, parent }
    , avatars_ { avatars }
    , own_avatar_ { std::move(own_avatar) }
{
    connect(&avatars_, &AvatarStore::emoji_changed, this, [this](const QString& origin) {
        if (origin == actions_.origin()) {
            emit emojis_changed();
        }
    });

    connect(&avatars_, &AvatarStore::changed, this, [this] { emit emojis_changed(); });
}

QString GuildEmojis::avatar(const core::Member& member) const
{
    QString id = QString::fromStdString(member.id);
    QString file = state_ && member.id == state_->self.id && own_avatar_ ? own_avatar_() : QString { };

    if (file.isEmpty() && member.avatar) {
        file = avatars_.file(QString::fromStdString(member.issuer), QString::fromStdString(*member.avatar));
    }

    return avatar_url(file, ui::member_name(member), id);
}

void GuildEmojis::set_state(const GuildStatePtr& state)
{
    state_ = state;
    emit emojis_changed();
    emit draft_changed();
}

QVariantList GuildEmojis::emojis() const
{
    QVariantList list;

    if (!state_) {
        return list;
    }

    for (const core::Emoji& emoji : state_->emojis) {
        QString file = avatars_.emoji_file(actions_.origin(), QString::fromStdString(emoji.hash));

        const core::Member* creator = emoji.creator_id ? find_member(state_.get(), *emoji.creator_id) : nullptr;

        list.append(QVariantMap {
            { QStringLiteral("id"), QString::fromStdString(emoji.id) },
            { QStringLiteral("name"), QString::fromStdString(emoji.name) },
            { QStringLiteral("picture"), file.isEmpty() ? QString { } : QUrl::fromLocalFile(file).toString() },
            { QStringLiteral("animated"), emoji.animated },
            { QStringLiteral("creator_known"), creator != nullptr },
            { QStringLiteral("creator_name"), creator != nullptr ? ui::member_name(*creator) : QString { } },
            { QStringLiteral("creator_username"), creator != nullptr && creator->username ? QStringLiteral("@") + QString::fromStdString(*creator->username) : QString { } },
            { QStringLiteral("creator_avatar"), creator != nullptr ? avatar(*creator) : QString { } },
        });
    }

    return list;
}

void GuildEmojis::set_name(const QString& name)
{
    if (name != name_) {
        name_ = name;
        emit draft_changed();
        set_status({ });
    }
}

QString GuildEmojis::name_problem() const
{
    return name_.isEmpty() ? qtTrId("guild_emojis.type_name_for_emoji") : problem_with(name_);
}

QString GuildEmojis::problem_with(const QString& name, const QString& except) const
{
    if (!valid_name(name)) {
        return qtTrId("guild_emojis.names_2_32_letters");
    }

    if (state_) {
        for (const core::Emoji& emoji : state_->emojis) {
            if (QString::fromStdString(emoji.name) == name && QString::fromStdString(emoji.id) != except) {
                return qtTrId("guild_emojis.guild_already_has_emoji").arg(name);
            }
        }
    }

    return { };
}

void GuildEmojis::add()
{
    if (busy() || !state_ || !state_->permissions.manage_emojis || !name_problem().isEmpty()) {
        return;
    }

    FileRequest::Options options { .title = qtTrId("guild_emojis.choose_emoji_image"), .filters = { qtTrId("guild_emojis.pictures_png_jpg_jpeg") }, .window = window_ };

    FileRequest::ask(this, options, [this](const QStringList& paths) {
        QFile file { paths.front() };

        if (file.size() > MAX_IMAGE_BYTES) {
            set_status(qtTrId("guild_emojis.emoji_images_at_most"), true);
            return;
        }

        if (!file.open(QIODevice::ReadOnly)) {
            set_status(qtTrId("guild_emojis.image_could_not_read"), true);
            return;
        }

        QByteArray bytes = file.readAll();
        QString type = QMimeDatabase().mimeTypeForData(bytes).name();

        if (type != u"image/png" && type != u"image/jpeg" && type != u"image/webp" && type != u"image/gif") {
            set_status(qtTrId("guild_emojis.emojis_png_jpeg_webp"), true);
            return;
        }

        set_busy(true);
        set_status(qtTrId("guild_emojis.saving"));

        actions_.run(
            core::manage::CreateEmoji { name_.toStdString(), bytes.toStdString(), type.toStdString() },
            [this](const core::GuildActionResult&) {
                set_busy(false);
                set_status(qtTrId("guild_emojis.added"));
                name_.clear();
                emit draft_changed();
            },
            [this](const QString& message) {
                set_busy(false);
                set_status(message, true);
            });
    });
}

void GuildEmojis::rename(const QString& id, const QString& name)
{
    if (busy() || !state_ || !state_->permissions.manage_emojis) {
        return;
    }

    if (QString problem = problem_with(name, id); !problem.isEmpty()) {
        set_status(problem, true);
        return;
    }

    save(core::manage::RenameEmoji { id.toStdString(), name.toStdString() });
}

void GuildEmojis::remove(const QString& id)
{
    if (!busy() && state_ && state_->permissions.manage_emojis) {
        save(core::manage::DeleteEmoji { id.toStdString() });
    }
}

} // namespace binguschat::ui
