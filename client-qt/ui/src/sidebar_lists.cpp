// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "sidebar_lists.hpp"

#include "avatar.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <binguschat/core/guild_state.hpp>

#include <QEvent>
#include <QHBoxLayout>
#include <QQmlError>
#include <QQuickWidget>

#include <utility>

namespace binguschat::ui {

namespace {

    QString status_name(const QVariant& presence)
    {
        if (!presence.isValid()) {
            return { };
        }

        switch (static_cast<core::PresenceStatus>(presence.toInt())) {
        case core::PresenceStatus::ONLINE:
            return QStringLiteral("online");
        case core::PresenceStatus::IDLE:
            return QStringLiteral("idle");
        case core::PresenceStatus::DO_NOT_DISTURB:
            return QStringLiteral("busy");
        case core::PresenceStatus::INVISIBLE:
        case core::PresenceStatus::OFFLINE:
            break;
        }

        return QStringLiteral("offline");
    }

} // namespace

SideRows::SideRows(AvatarStore& avatars, std::function<QString(const QString&)> own_picture, QObject* parent)
    : QStandardItemModel { parent }
    , avatars_ { avatars }
    , own_picture_ { std::move(own_picture) }
{
    connect(&avatars_, &AvatarStore::changed, this, &SideRows::refresh_pictures);
}

QVariant SideRows::data(const QModelIndex& index, int role) const
{
    if (role == MEMBER_STATUS) {
        return status_name(QStandardItemModel::data(index, MEMBER_PRESENCE));
    }

    if (role != MEMBER_PICTURE) {
        QVariant value = QStandardItemModel::data(index, role);

        // QML wants a value of the role's type on every row.
        if (!value.isValid()) {
            switch (role) {
            case Qt::ToolTipRole:
            case CHANNEL_ID:
            case MEMBER_ID:
            case MEMBER_COLOR:
                return QString { };
            case CHANNEL_KIND:
            case CHANNEL_UNREAD:
            case VOICE_FLAGS:
                return 0;
            default:
                break;
            }
        }

        return value;
    }

    QString id = QStandardItemModel::data(index, MEMBER_ID).toString();

    if (id.isEmpty()) {
        return QString { };
    }

    QString file = own_picture_(id);

    if (file.isEmpty()) {
        file = avatars_.file(QStandardItemModel::data(index, MEMBER_ISSUER).toString(), QStandardItemModel::data(index, MEMBER_AVATAR).toString());
    }

    return avatar_url(file, QStandardItemModel::data(index, Qt::DisplayRole).toString(), id);
}

QHash<int, QByteArray> SideRows::roleNames() const
{
    return {
        { Qt::DisplayRole, "name" },
        { Qt::ToolTipRole, "tip" },
        { CHANNEL_ID, "channel" },
        { CHANNEL_KIND, "kind" },
        { CHANNEL_UNREAD, "unread" },
        { VOICE_FLAGS, "flags" },
        { MEMBER_ID, "member" },
        { MEMBER_COLOR, "tint" },
        { MEMBER_PICTURE, "picture" },
        { MEMBER_STATUS, "status" },
    };
}

void SideRows::refresh_pictures()
{
    if (rowCount() > 0) {
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0), { MEMBER_PICTURE });
    }
}

SideList::SideList(SideRows& rows, QObject* parent)
    : QObject { parent }
    , rows_ { rows }
{
    connect(&rows_, &QAbstractItemModel::modelAboutToBeReset, this, &SideList::refill_started);
}

QAbstractItemModel* SideList::rows() const noexcept
{
    return &rows_;
}

void SideList::set_current(const QString& key)
{
    if (key != current_) {
        current_ = key;
        emit current_changed();
    }
}

void SideList::set_heading(const QString& heading)
{
    if (heading != heading_) {
        heading_ = heading;
        emit heading_changed();
    }
}

void SideList::set_note(const QString& note)
{
    if (note != note_) {
        note_ = note;
        emit note_changed();
    }
}

void SideList::click(int row, QPointF position)
{
    emit clicked(row, position);
}

void SideList::double_click(int row)
{
    emit double_clicked(row);
}

void SideList::open_apart(int row)
{
    emit opened_apart(row);
}

void SideList::request_menu(int row, QPointF position)
{
    emit menu_requested(row, position);
}

void SideList::move(int by)
{
    int count = rows_.rowCount();
    int from = -1;

    for (int row = 0; row < count; ++row) {
        if (rows_.index(row, 0).data(CHANNEL_ID).toString() == current_ && rows_.item(row)->isSelectable()) {
            from = row;
            break;
        }
    }

    int step = by < 0 ? -1 : 1;

    for (int row = from < 0 && step < 0 ? count - 1 : from + step; row >= 0 && row < count; row += step) {
        if (rows_.item(row)->isSelectable()) {
            emit clicked(row, { });
            return;
        }
    }
}

void SideList::refilled(bool keep_place)
{
    emit refill_done(keep_place);
}

SideListView::SideListView(SideRows& rows, const QString& component, QWidget* parent)
    : QWidget { parent }
    , rows_ { rows }
    , list_ { new SideList { rows, this } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    quick_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick_->setClearColor(theme_tokens().sidebar);
    quick_->setInitialProperties({ { QStringLiteral("list"), QVariant::fromValue(list_) } });
    quick_->loadFromModule(QStringLiteral("Binguschat"), component);

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    auto* layout = new QHBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    auto global = [this](QPointF position) { return quick_->mapToGlobal(position.toPoint()); };

    connect(list_, &SideList::clicked, this, [this, global](int row, QPointF position) { emit clicked(row, global(position)); });
    connect(list_, &SideList::double_clicked, this, &SideListView::double_clicked);
    connect(list_, &SideList::opened_apart, this, &SideListView::opened_apart);
    connect(list_, &SideList::menu_requested, this, [this, global](int row, QPointF position) { emit menu_requested(row, global(position)); });
}

SideListView::~SideListView()
{
    // The view lets go of the list before it goes.
    delete quick_;
}

SideRows* SideListView::model() const noexcept
{
    return &rows_;
}

SideList& SideListView::list() const noexcept
{
    return *list_;
}

const QString& SideListView::current() const noexcept
{
    return list_->current();
}

void SideListView::click(int row)
{
    list_->click(row, { });
}

void SideListView::open_apart(int row)
{
    list_->open_apart(row);
}

void SideListView::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);

    if (event->type() == QEvent::PaletteChange) {
        quick_->setClearColor(theme_tokens().sidebar);
    }
}

} // namespace binguschat::ui
