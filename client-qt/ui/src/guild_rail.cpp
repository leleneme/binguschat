// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_rail.hpp"

#include "emoji.hpp"
#include "emoji_image.hpp"
#include "guild_store.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QPainter>
#include <QQmlError>
#include <QQuickWidget>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <optional>

namespace binguschat::ui {

namespace {

    // Corner radius as a share of the icon's size: a rounded rectangle, not a circle.
    constexpr double CORNER = 0.25;

    QString tooltip(const GuildEntry& guild)
    {
        QString text = guild.name() + QStringLiteral("\n") + guild.origin;

        if (guild.status == GuildEntry::Status::LOADING) {
            text += QStringLiteral("\n") + GuildRail::tr("Loading…");
        } else if (!guild.failure.isEmpty()) {
            text += QStringLiteral("\n") + guild.failure;
        }

        return text;
    }

} // namespace

GuildRailModel::GuildRailModel(GuildStore& store, QObject* parent)
    : QAbstractListModel { parent }
    , store_ { store }
{
    for (const QString& origin : store_.origins()) {
        update_guild(origin);
    }

    connect(&store_, &GuildStore::guild_added, this, &GuildRailModel::update_guild);
    connect(&store_, &GuildStore::guild_changed, this, &GuildRailModel::update_guild);
    connect(&store_, &GuildStore::unread_changed, this, &GuildRailModel::update_guild);
    connect(&store_, &GuildStore::connection_changed, this, &GuildRailModel::update_guild);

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
        return GuildRail::initials(guild->name());
    case COLOR:
        return GuildRail::color_for(guild->state ? QString::fromStdString(guild->state->guild_id) : origin);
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

GuildRail::GuildRail(GuildStore& store, QWidget* parent)
    : QWidget { parent }
    , model_ { new GuildRailModel { store, this } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    setFixedWidth(WIDTH);

    quick_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick_->setClearColor(theme_tokens().rail);
    quick_->setInitialProperties({ { QStringLiteral("guilds"), QVariant::fromValue(model_) } });
    quick_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("GuildRail"));

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    auto* layout = new QHBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    connect(model_, &GuildRailModel::chosen, this, &GuildRail::guild_selected);
    connect(model_, &GuildRailModel::add_requested, this, &GuildRail::add_requested);

    connect(model_, &GuildRailModel::menu_requested, this, [this](const QString& origin, QPointF position) {
        emit menu_requested(origin, quick_->mapToGlobal(position.toPoint()));
    });
}

GuildRail::~GuildRail()
{
    // The view lets go of the model before it goes.
    delete quick_;
}

QAbstractItemModel* GuildRail::model() const noexcept
{
    return model_;
}

QString GuildRail::current_origin() const
{
    return model_->current();
}

void GuildRail::select(const QString& origin)
{
    model_->choose(origin);
}

void GuildRail::show_selected(const QString& origin)
{
    model_->set_current(model_->match(model_->index(0), GuildRailModel::ORIGIN, origin, 1, Qt::MatchExactly).isEmpty() ? QString { } : origin);
}

QString GuildRail::initials(const QString& name)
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

QColor GuildRail::color_for(const QString& key)
{
    // Spread hues; keep saturation and value where white text stays readable in both themes.
    int hue = static_cast<int>(qHash(key) % 360U);
    return QColor::fromHsv(hue, 120, 165);
}

void GuildRail::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);

    if (event->type() == QEvent::PaletteChange) {
        quick_->setClearColor(theme_tokens().rail);
    }
}

void paint_guild_icon(QPainter& painter, const QRectF& icon, const QColor& fill, const QString& initials, QFont font)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    qreal radius = icon.width() * CORNER;
    QLinearGradient gradient { icon.topLeft(), icon.bottomLeft() };
    gradient.setColorAt(0, fill.lighter(110));
    gradient.setColorAt(1, fill.darker(108));
    painter.setPen(QPen { QColor { 0, 0, 0, 40 }, 1 });
    painter.setBrush(gradient);
    painter.drawRoundedRect(icon.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);

    font = bold_font(font);
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(icon.width() * 2 / 5))));
    painter.setFont(font);
    painter.setPen(Qt::white);
    emoji::draw_text_centered(painter, icon, initials);
    painter.restore();
}

} // namespace binguschat::ui
