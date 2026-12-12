// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_rail.hpp"

#include "avatar.hpp"
#include "emoji.hpp"
#include "guild_store.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QRegularExpression>

#include <algorithm>
#include <optional>

namespace binguschat::ui {

namespace {

    QString tooltip(const GuildEntry& guild)
    {
        QString text = guild.name() + QStringLiteral("\n") + guild.origin;

        if (guild.status == GuildEntry::Status::LOADING) {
            text += QStringLiteral("\n") + GuildRailModel::tr("Loading…");
        } else if (!guild.failure.isEmpty()) {
            text += QStringLiteral("\n") + guild.failure;
        }

        return text;
    }

} // namespace

QString guild_picture(AvatarStore& avatars, const GuildEntry& guild)
{
    QString file = avatars.guild_file(guild.origin, guild.icon_hash());
    return file.isEmpty() ? QString { } : avatar_url(file, guild.name(), guild.origin);
}

GuildRailModel::GuildRailModel(GuildStore& store, AvatarStore& avatars, QObject* parent)
    : QAbstractListModel { parent }
    , store_ { store }
    , avatars_ { avatars }
{
    for (const QString& origin : store_.origins()) {
        update_guild(origin);
    }

    connect(&store_, &GuildStore::guild_added, this, &GuildRailModel::update_guild);
    connect(&store_, &GuildStore::guild_changed, this, &GuildRailModel::update_guild);
    connect(&store_, &GuildStore::unread_changed, this, &GuildRailModel::update_guild);
    connect(&store_, &GuildStore::connection_changed, this, &GuildRailModel::update_guild);
    connect(&avatars_, &AvatarStore::guild_changed, this, &GuildRailModel::update_guild);

    connect(&store_, &GuildStore::guild_removed, this, [this](const QString& origin) {
        if (int row = row_of(origin); row >= 0) {
            beginRemoveRows({ }, row, row);
            origins_.removeAt(row);
            endRemoveRows();
        }

        if (current_ == origin) {
            set_current({ });
            emit chosen({ });
        }
    });
}

int GuildRailModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(origins_.size());
}

QVariant GuildRailModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= origins_.size()) {
        return { };
    }

    const QString& origin = origins_.at(index.row());
    const GuildEntry* guild = store_.find(origin);

    if (guild == nullptr) {
        return { };
    }

    switch (role) {
    case ORIGIN:
        return origin;
    case Qt::DisplayRole:
    case NAME:
        return guild->name();
    case INITIALS:
        return GuildRailModel::initials(guild->name());
    case PICTURE:
        return guild_picture(avatars_, *guild);
    case COLOR:
        return GuildRailModel::color_for(guild->state ? QString::fromStdString(guild->state->guild_id) : origin);
    case UNREAD:
        return guild->has_unread();
    case MENTIONS:
        return guild->mentions;
    case UNAVAILABLE:
        return !guild->state;
    case Qt::ToolTipRole:
    case TIP:
        return tooltip(*guild);
    default:
        return { };
    }
}

QHash<int, QByteArray> GuildRailModel::roleNames() const
{
    return {
        { ORIGIN, "origin" },
        { NAME, "name" },
        { INITIALS, "initials" },
        { PICTURE, "picture" },
        { COLOR, "color" },
        { UNREAD, "unread" },
        { MENTIONS, "mentions" },
        { UNAVAILABLE, "unavailable" },
        { TIP, "tip" },
    };
}

void GuildRailModel::set_current(const QString& origin)
{
    if (origin != current_) {
        current_ = origin;
        emit current_changed();
    }
}

void GuildRailModel::choose(const QString& origin)
{
    if (origin != current_ && row_of(origin) >= 0) {
        set_current(origin);
        emit chosen(origin);
    }
}

void GuildRailModel::add()
{
    emit add_requested();
}

void GuildRailModel::request_menu(const QString& origin, QPointF position)
{
    emit menu_requested(origin, position);
}

void GuildRailModel::update_guild(const QString& origin)
{
    if (store_.find(origin) == nullptr) {
        return;
    }

    int row = row_of(origin);

    if (row < 0) {
        row = static_cast<int>(origins_.size());
        beginInsertRows({ }, row, row);
        origins_.append(origin);
        endInsertRows();
        return;
    }

    emit dataChanged(index(row), index(row));
}

int GuildRailModel::row_of(const QString& origin) const
{
    return origin.isEmpty() ? -1 : static_cast<int>(origins_.indexOf(origin));
}

QString GuildRailModel::initials(const QString& name)
{
    static const QRegularExpression SEPARATORS { QStringLiteral("[\\s._-]+") };
    QStringList words = name.split(SEPARATORS, Qt::SkipEmptyParts);
    QString letters;
    int count = 0;

    for (const QString& word : words) {
        // An emoji stands for itself; any other first letter in capitals.
        if (std::optional<emoji::Match> match = emoji::match_at(word, 0)) {
            letters += word.first(match->length);
        } else {
            letters += word.first(word.front().isHighSurrogate() && word.size() > 1 ? 2 : 1).toUpper();
        }

        if (++count == 2) {
            break;
        }
    }

    return letters.isEmpty() ? QStringLiteral("?") : letters;
}

QColor GuildRailModel::color_for(const QString& key)
{
    // Spread hues; keep saturation and value where white text stays readable in both themes.
    int hue = static_cast<int>(qHash(key) % 360U);
    return QColor::fromHsv(hue, 120, 165);
}

} // namespace binguschat::ui
