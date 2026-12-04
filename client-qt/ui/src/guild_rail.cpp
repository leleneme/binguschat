// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "guild_rail.hpp"
#include "style.hpp"

#include "emoji.hpp"
#include "emoji_image.hpp"
#include "guild_store.hpp"
#include "icons.hpp"

#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QStandardItemModel>

#include <algorithm>
#include <cmath>
#include <optional>

namespace binguschat::ui {

namespace {

    // Corner radius as a share of the icon's size: a rounded rectangle, not a circle.
    constexpr double CORNER = 0.25;

    constexpr int ROW_HEIGHT = GuildRail::ICON + 8;

    // Above the add button, after the guilds: a short line with room around it.
    constexpr int SEPARATOR = 9;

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

GuildRail::GuildRail(GuildStore& store, QWidget* parent)
    : QListView { parent }
    , store_ { store }
{
    model_ = new QStandardItemModel { this };
    setModel(model_);
    setItemDelegate(new GuildRailDelegate { this });

    setFixedWidth(WIDTH);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setMouseTracking(true);
    setSpacing(0);
    apply_background();

    // The add button is always last.
    auto* add = new QStandardItem { };
    add->setData(true, ADD_BUTTON);
    add->setToolTip(tr("Join a guild"));
    add->setEditable(false);
    model_->appendRow(add);

    for (const QString& origin : store_.origins()) {
        update_guild(origin);
    }

    connect(&store_, &GuildStore::guild_added, this, &GuildRail::update_guild);
    connect(&store_, &GuildStore::guild_changed, this, &GuildRail::update_guild);
    connect(&store_, &GuildStore::unread_changed, this, &GuildRail::update_guild);
    connect(&store_, &GuildStore::connection_changed, this, &GuildRail::update_guild);

    connect(&store_, &GuildStore::guild_removed, this, [this](const QString& origin) {
        if (QStandardItem* found = item(origin)) {
            model_->removeRow(found->row());
        }

        if (current_ == origin) {
            current_.clear();
            emit guild_selected({ });
        }
    });

    connect(this, &QListView::clicked, this, [this](const QModelIndex& index) {
        if (index.data(ADD_BUTTON).toBool()) {
            // The add button never stays selected.
            select(current_);
            emit add_requested();
            return;
        }

        QString origin = index.data(ORIGIN).toString();

        if (origin != current_) {
            current_ = origin;
            emit guild_selected(origin);
        }
    });
}

QString GuildRail::current_origin() const
{
    return current_;
}

void GuildRail::select(const QString& origin)
{
    QStandardItem* found = item(origin);

    if (found == nullptr) {
        clearSelection();
        return;
    }

    setCurrentIndex(found->index());

    if (origin != current_) {
        current_ = origin;
        emit guild_selected(origin);
    }
}

void GuildRail::show_selected(const QString& origin)
{
    QStandardItem* found = item(origin);
    current_ = found != nullptr ? origin : QString { };

    if (found == nullptr) {
        clearSelection();
        return;
    }

    setCurrentIndex(found->index());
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
    QListView::changeEvent(event);

    if (event->type() == QEvent::PaletteChange) {
        apply_background();
    }
}

void GuildRail::update_guild(const QString& origin)
{
    const GuildEntry* guild = store_.find(origin);

    if (guild == nullptr) {
        return;
    }

    QStandardItem* row = item(origin);

    if (row == nullptr) {
        row = new QStandardItem { };
        row->setEditable(false);
        row->setData(origin, ORIGIN);
        model_->insertRow(model_->rowCount() - 1, row);
    }

    QString key = guild->state ? QString::fromStdString(guild->state->guild_id) : origin;

    row->setData(guild->name(), Qt::DisplayRole);
    row->setData(initials(guild->name()), INITIALS);
    row->setData(color_for(key), COLOR);
    row->setData(guild->has_unread(), UNREAD);
    row->setData(guild->mentions, MENTIONS);
    row->setData(!guild->state, UNAVAILABLE);
    row->setToolTip(tooltip(*guild));
}

void GuildRail::apply_background()
{
    // A shade darker than the window, like a sidebar.
    QPalette colors = palette();
    QColor window = colors.color(QPalette::Window);
    colors.setColor(QPalette::Base, window.lightness() > 128 ? window.darker(108) : window.darker(125));

    // Set only on the viewport, so changing it does not trigger another palette change here.
    viewport()->setPalette(colors);
    viewport()->setAutoFillBackground(true);
    viewport()->setBackgroundRole(QPalette::Base);
}

QStandardItem* GuildRail::item(const QString& origin) const
{
    for (int row = 0; row < model_->rowCount(); ++row) {
        QStandardItem* found = model_->item(row);

        if (found->data(ORIGIN).toString() == origin && !origin.isEmpty()) {
            return found;
        }
    }

    return nullptr;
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

void GuildRailDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    const QPalette& palette = option.palette;
    QRect cell = option.rect;
    QRectF icon { cell.center().x() - GuildRail::ICON / 2.0 + 2, cell.center().y() - GuildRail::ICON / 2.0, GuildRail::ICON, GuildRail::ICON };
    double radius = GuildRail::ICON * CORNER;
    bool selected = option.state.testFlag(QStyle::State_Selected);
    bool hovered = option.state.testFlag(QStyle::State_MouseOver);

    // The pill on the left edge: tall when selected, short for unread, medium on hover.
    int pill = selected ? 24 : index.data(GuildRail::UNREAD).toBool() ? 8 : hovered ? 14 : 0;

    if (pill > 0 && !index.data(GuildRail::ADD_BUTTON).toBool()) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(palette.color(QPalette::WindowText));
        painter->drawRoundedRect(QRectF { static_cast<double>(cell.left()) - 2, cell.center().y() - pill / 2.0, 5, static_cast<double>(pill) }, 2.5, 2.5);
    }

    if (index.data(GuildRail::ADD_BUTTON).toBool()) {
        if (index.row() > 0) {
            QPointF middle { icon.center().x(), cell.top() + SEPARATOR / 2.0 };
            QColor line = palette.color(QPalette::PlaceholderText);
            line.setAlpha(70);
            painter->setPen(QPen { line, 1 });
            painter->drawLine(middle - QPointF { 14, 0 }, middle + QPointF { 14, 0 });
            icon.translate(0, SEPARATOR / 2.0);
        }

        QColor color = palette.color(hovered ? QPalette::ButtonText : QPalette::PlaceholderText);
        QPen dashes { color, 1 };
        dashes.setDashPattern({ 3, 3 });
        painter->setPen(dashes);
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(icon.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);

        QRectF plus { 0, 0, 18, 18 };
        plus.moveCenter(icon.center());
        painter->drawPixmap(plus, feather_pixmap(QStringLiteral("plus"), 18, color, painter->device()->devicePixelRatioF()), { });
        painter->restore();
        return;
    }

    if (index.data(GuildRail::UNAVAILABLE).toBool()) {
        painter->setOpacity(0.45);
    }

    QColor fill = index.data(GuildRail::COLOR).value<QColor>();

    if (selected || hovered) {
        fill = fill.lighter(112);
    }

    paint_guild_icon(*painter, icon, fill, index.data(GuildRail::INITIALS).toString(), option.font);
    painter->setOpacity(1.0);

    // Mentions: a red badge on the bottom-right corner.
    int mentions = index.data(GuildRail::MENTIONS).toInt();

    if (mentions > 0) {
        QString count = mentions > 99 ? QStringLiteral("99+") : QString::number(mentions);
        QFont small = option.font;
        small = bold_font(small);
        small.setPixelSize(10);
        QFontMetrics metrics { small };
        double width = std::max(16.0, metrics.horizontalAdvance(count) + 8.0);
        QRectF badge { icon.right() - width + 4, icon.bottom() - 12, width, 16 };

        painter->setPen(QPen { palette.color(QPalette::Base), 2 });
        painter->setBrush(badge_color());
        painter->drawRoundedRect(badge, 8, 8);
        painter->setFont(small);
        painter->setPen(Qt::white);
        painter->drawText(badge, Qt::AlignCenter, count);
    }

    painter->restore();
}

QSize GuildRailDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const
{
    bool separated = index.data(GuildRail::ADD_BUTTON).toBool() && index.row() > 0;
    return { GuildRail::WIDTH, ROW_HEIGHT + (separated ? SEPARATOR : 0) };
}

} // namespace binguschat::ui
