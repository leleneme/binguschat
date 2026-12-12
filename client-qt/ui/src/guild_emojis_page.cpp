// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings_pages.hpp"

#include "avatar.hpp"
#include "context_menu.hpp"

#include <QFile>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QUrl>

#include <utility>

namespace binguschat::ui {

namespace {

    constexpr qint64 MAX_IMAGE_BYTES = 256 * 1024;

    bool valid_name(const QString& name)
    {
        static const QRegularExpression PATTERN { QStringLiteral("^[A-Za-z0-9_]{2,32}$") };
        return PATTERN.match(name).hasMatch();
    }

} // namespace

GuildEmojis::GuildEmojis(GuildActions& actions, AvatarStore& avatars, QObject* parent)
    : GuildSection { actions, parent }
    , avatars_ { avatars }
{
    connect(&avatars_, &AvatarStore::emoji_changed, this, [this](const QString& origin) {
        if (origin == actions_.origin()) {
            emit emojis_changed();
        }
    });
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

        list.append(QVariantMap {
            { QStringLiteral("id"), QString::fromStdString(emoji.id) },
            { QStringLiteral("name"), QString::fromStdString(emoji.name) },
            { QStringLiteral("picture"), file.isEmpty() ? QString { } : QUrl::fromLocalFile(file).toString() },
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
    return name_.isEmpty() ? tr("Type a name for the emoji first.") : problem_with(name_);
}

QString GuildEmojis::problem_with(const QString& name, const QString& except) const
{
    if (!valid_name(name)) {
        return tr("Names are 2 to 32 letters, digits or underscores.");
    }

    if (state_) {
        for (const core::Emoji& emoji : state_->emojis) {
            if (QString::fromStdString(emoji.name) == name && QString::fromStdString(emoji.id) != except) {
                return tr("The guild already has an emoji named :%1:.").arg(name);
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

    FileRequest::Options options { .title = tr("Choose Emoji Image"), .filters = { tr("Pictures (*.png *.jpg *.jpeg *.webp *.gif)") }, .window = window_ };

    FileRequest::ask(this, options, [this](const QStringList& paths) {
        QFile file { paths.front() };

        if (file.size() > MAX_IMAGE_BYTES) {
            set_status(tr("Emoji images are at most 256 KiB."), true);
            return;
        }

        if (!file.open(QIODevice::ReadOnly)) {
            set_status(tr("The image could not be read."), true);
            return;
        }

        QByteArray bytes = file.readAll();
        QString type = QMimeDatabase().mimeTypeForData(bytes).name();

        if (type != u"image/png" && type != u"image/jpeg" && type != u"image/webp" && type != u"image/gif") {
            set_status(tr("Emojis are PNG, JPEG, WebP or GIF images."), true);
            return;
        }

        set_busy(true);
        set_status(tr("Saving…"));

        actions_.run(
            core::manage::CreateEmoji { name_.toStdString(), bytes.toStdString(), type.toStdString() },
            [this](const core::GuildActionResult&) {
                set_busy(false);
                set_status(tr("Added."));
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
