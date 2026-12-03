// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "sidebar_lists.hpp"

#include "avatar.hpp"
#include "client_page.hpp"
#include "emoji.hpp"
#include "emoji_image.hpp"
#include "icons.hpp"
#include "presence_store.hpp"
#include "style.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QPainter>
#include <QPixmapCache>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace binguschat::ui {

void RowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem inset = option;
    inset.rect.adjust(0, 0, 0, 0);
    QStyledItemDelegate::paint(painter, inset, index);
}

QSize RowDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    return { size.width() + 12, size.height() + 6 };
}

ChannelDelegate::ChannelDelegate(AvatarStore& avatars, std::function<QString(const QString&)> own_picture, QObject* parent)
    : RowDelegate { parent }
    , avatars_ { avatars }
    , own_picture_ { std::move(own_picture) }
{
}

QSize ChannelDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QSize size = RowDelegate::sizeHint(option, index);

    switch (index.data(CHANNEL_KIND).toInt()) {
    case SECTION_HEADING:
        return { size.width(), 28 };
    case VOICE_MEMBER:
        return { size.width(), VOICE_AVATAR_SIDE + 8 };
    default:
        return size;
    }
}

void ChannelDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem item = option;
    initStyleOption(&item, index);

    QString name = item.text;
    item.text.clear();

    int kind = index.data(CHANNEL_KIND).toInt();

    if (kind == SECTION_HEADING) {
        paint_heading(painter, item, name);
        return;
    }

    const QWidget* widget = item.widget;
    QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &item, painter, widget);

    if (kind == VOICE_MEMBER) {
        paint_voice_member(painter, item, index, name);
    } else {
        paint_text(painter, item, index, name);
    }
}

void ChannelDelegate::paint_heading(QPainter* painter, const QStyleOptionViewItem& item, const QString& name) const
{
    QFont font = bold_font(item.font);
    font.setPixelSize(11);

    painter->save();
    painter->setFont(font);
    painter->setPen(item.palette.color(QPalette::PlaceholderText));
    painter->drawText(QRectF { item.rect }.adjusted(10, 0, -10, -3), Qt::AlignLeft | Qt::AlignBottom, name);
    painter->restore();
}

void ChannelDelegate::paint_text(QPainter* painter, const QStyleOptionViewItem& item, const QModelIndex& index, const QString& name) const
{
    bool selected = item.state.testFlag(QStyle::State_Selected);
    bool voice = index.data(CHANNEL_KIND).toInt() == VOICE_CHANNEL;
    bool in_call = index.data(VOICE_FLAGS).toInt() & VOICE_IN_CALL;
    QColor text = selected ? QColor { Qt::white } : item.palette.color(QPalette::Text);
    QColor glyph_color = selected ? QColor { 255, 255, 255, 217 } : in_call ? online_color() : item.palette.color(QPalette::PlaceholderText);
    QRectF area = QRectF { item.rect }.adjusted(10, 0, -8, 0);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    if (quint64 unread = index.data(ClientPage::CHANNEL_UNREAD).toULongLong(); unread > 0) {
        QFont font = bold_font(item.font);
        font.setPixelSize(10);

        QString count = unread > 999 ? QStringLiteral("999+") : QString::number(unread);
        qreal width = std::max(18.0, QFontMetricsF { font }.horizontalAdvance(count) + 10.0);
        QRectF badge { area.right() - width, area.center().y() - 7.5, width, 15.0 };

        bool dark = item.palette.color(QPalette::Window).lightness() < 128;
        QColor fill = selected ? QColor { 255, 255, 255, 230 } : dark ? QColor { 255, 255, 255, 56 } : QColor { 0, 0, 0, 71 };

        painter->setPen(Qt::NoPen);
        painter->setBrush(fill);
        painter->drawRoundedRect(badge, 7.5, 7.5);
        painter->setFont(font);
        painter->setPen(selected ? item.palette.color(QPalette::Highlight) : QColor { Qt::white });
        painter->drawText(badge, Qt::AlignCenter, count);

        area.setRight(badge.left() - 6);
    }

    QRectF glyph { area.left(), area.top(), 14, area.height() };

    if (voice) {
        qreal ratio = item.widget != nullptr ? item.widget->devicePixelRatioF() : 1.0;
        QRectF icon { 0, 0, 14, 14 };
        icon.moveCenter(glyph.center());
        painter->drawPixmap(icon.topLeft(), feather_pixmap(QStringLiteral("volume-2"), 14, glyph_color, ratio));
    } else {
        QFont regular = item.font;
        regular.setWeight(QFont::Normal);
        regular.setVariableAxis(QFont::Tag { "wght" }, 400.0F);
        painter->setFont(regular);
        painter->setPen(glyph_color);
        painter->drawText(glyph, Qt::AlignCenter, QStringLiteral("#"));
    }

    area.setLeft(glyph.right() + 4);
    painter->setFont(item.font);
    painter->setPen(text);

    QFontMetricsF metrics { item.font };
    QString shown = emoji::elided_text(metrics, name, area.width());
    emoji::draw_text(*painter, QPointF { area.left(), area.top() + (area.height() - metrics.height()) / 2 + metrics.ascent() }, shown);

    painter->restore();
}

void ChannelDelegate::paint_voice_member(QPainter* painter, const QStyleOptionViewItem& item, const QModelIndex& index, const QString& name) const
{
    int flags = index.data(VOICE_FLAGS).toInt();
    qreal ratio = item.widget != nullptr ? item.widget->devicePixelRatioF() : 1.0;
    QRectF area = QRectF { item.rect }.adjusted(28, 0, -8, 0);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    // The icons, from the right.
    struct Icon {
        const char* name;
        bool shown;
        QColor color;
    };

    QColor muted = item.palette.color(QPalette::PlaceholderText);
    const std::array<Icon, 4> icons { {
        { "monitor", (flags & VOICE_SCREEN) != 0, muted },
        { "video", (flags & VOICE_CAMERA) != 0, muted },
        { "volume-x", (flags & VOICE_SELF_DEAF) != 0, muted },
        { "mic-off", (flags & (VOICE_SELF_MUTE | VOICE_SERVER_MUTE)) != 0, (flags & VOICE_SERVER_MUTE) != 0 ? error_color() : muted },
    } };

    constexpr int ICON_SIDE = 14;

    for (const Icon& icon : icons) {
        if (!icon.shown) {
            continue;
        }

        QRectF box { area.right() - ICON_SIDE, area.center().y() - ICON_SIDE / 2.0, ICON_SIDE, ICON_SIDE };
        painter->drawPixmap(box.topLeft(), feather_pixmap(QString::fromLatin1(icon.name), ICON_SIDE, icon.color, ratio));
        area.setRight(box.left() - 4);
    }

    QString id = index.data(MEMBER_ID).toString();
    QString file = own_picture_(id);

    if (file.isEmpty()) {
        file = avatars_.file(index.data(MEMBER_ISSUER).toString(), index.data(MEMBER_AVATAR).toString());
    }

    QRectF avatar { area.left(), area.center().y() - VOICE_AVATAR_SIDE / 2.0, VOICE_AVATAR_SIDE, VOICE_AVATAR_SIDE };
    paint_avatar(*painter, avatar, avatar_pixmap(file, VOICE_AVATAR_SIDE, ratio), name, id);

    if ((flags & VOICE_SPEAKING) != 0) {
        double radius = VOICE_AVATAR_SIDE * 0.25 + 1;
        painter->setPen(QPen { online_color(), 2 });
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(avatar.adjusted(-1, -1, 1, 1), radius, radius);
    }

    area.setLeft(avatar.right() + 7);
    painter->setFont(item.font);
    painter->setPen(item.palette.color(QPalette::Text));

    QFontMetricsF metrics { item.font };
    QString shown = emoji::elided_text(metrics, name, area.width());
    emoji::draw_text(*painter, QPointF { area.left(), area.top() + (area.height() - metrics.height()) / 2 + metrics.ascent() }, shown);

    painter->restore();
}

MemberDelegate::MemberDelegate(AvatarStore& avatars, std::function<QString(const QString&)> own_picture, QObject* parent)
    : RowDelegate { parent }
    , avatars_ { avatars }
    , own_picture_ { std::move(own_picture) }
{
}

QSize MemberDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QSize size = RowDelegate::sizeHint(option, index);
    return { size.width(), std::max(size.height(), MEMBER_AVATAR_SIDE + 10) };
}

void MemberDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem item = option;
    initStyleOption(&item, index);

    if (emoji::find_all(item.text).empty()) {
        RowDelegate::paint(painter, option, index);
        return;
    }

    const QWidget* widget = item.widget;
    QStyle* style = widget != nullptr ? widget->style() : QApplication::style();

    QRectF area = style->subElementRect(QStyle::SE_ItemViewItemText, &item, widget);
    QString name = std::exchange(item.text, { });
    style->drawControl(QStyle::CE_ItemViewItem, &item, painter, widget);

    // The style keeps a margin at each side of the text.
    int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &item, widget) + 1;
    area.adjust(margin, 0, -margin, 0);

    bool selected = item.state.testFlag(QStyle::State_Selected);
    QFontMetricsF metrics { item.font };
    QString shown = emoji::elided_text(metrics, name, area.width());

    painter->save();
    painter->setFont(item.font);
    painter->setPen(item.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
    emoji::draw_text(*painter, QPointF { area.left(), area.top() + (area.height() - metrics.height()) / 2 + metrics.ascent() }, shown);
    painter->restore();
}

void MemberDelegate::initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const
{
    RowDelegate::initStyleOption(option, index);

    QString id = index.data(MEMBER_ID).toString();

    // A role heading: muted, in the colors of the theme as it is now.
    if (id.isEmpty()) {
        option->palette.setColor(QPalette::Text, option->palette.color(QPalette::PlaceholderText));
        return;
    }

    QString file = own_picture_(id);

    if (file.isEmpty()) {
        file = avatars_.file(index.data(MEMBER_ISSUER).toString(), index.data(MEMBER_AVATAR).toString());
    }

    // Offline members are dimmed, as in other chat apps; the others have a status dot.
    QVariant presence = index.data(MEMBER_PRESENCE);
    std::optional<core::PresenceStatus> status;

    if (presence.isValid()) {
        status = static_cast<core::PresenceStatus>(presence.toInt());
    }

    bool offline = status == core::PresenceStatus::OFFLINE;

    if (offline) {
        option->palette.setColor(QPalette::Text, option->palette.color(QPalette::PlaceholderText));
    }

    QColor ring = option->palette.color(QPalette::Window);
    qreal ratio = option->widget != nullptr ? option->widget->devicePixelRatioF() : 1.0;
    QString key = QStringLiteral("member-icon:%1:%2:%3:%4:%5:%6")
                      .arg(ratio)
                      .arg(id, file, option->text)
                      .arg(presence.isValid() ? presence.toInt() : -1)
                      .arg(ring.rgba());
    QPixmap icon;

    if (!QPixmapCache::find(key, &icon)) {
        int pixels = static_cast<int>(std::lround(MEMBER_AVATAR_SIDE * ratio));
        icon = QPixmap { pixels, pixels };
        icon.setDevicePixelRatio(ratio);
        icon.fill(Qt::transparent);

        QPainter painter { &icon };
        QRectF area { 0, 0, MEMBER_AVATAR_SIDE, MEMBER_AVATAR_SIDE };

        if (offline) {
            painter.setOpacity(0.45);
        }

        paint_avatar(painter, area, avatar_pixmap(file, MEMBER_AVATAR_SIDE, ratio), option->text, id);

        if (status && !offline) {
            paint_presence(painter, area, *status, ring);
        }

        painter.end();
        QPixmapCache::insert(key, icon);
    }

    option->features |= QStyleOptionViewItem::HasDecoration;
    option->icon = QIcon { icon };
    option->decorationSize = { MEMBER_AVATAR_SIDE, MEMBER_AVATAR_SIDE };
}

void sidebar_list(QAbstractItemView* view)
{
    view->viewport()->setBackgroundRole(QPalette::Window);
    view->setItemDelegate(new RowDelegate { view });
}

} // namespace binguschat::ui
