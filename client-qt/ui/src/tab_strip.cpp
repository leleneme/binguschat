// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "tab_strip.hpp"

#include "quick.hpp"
#include "style.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QQmlError>
#include <QQuickWidget>

namespace binguschat::ui {

int TabRows::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(tabs_.size());
}

QVariant TabRows::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= tabs_.size()) {
        return { };
    }

    const Tab& tab = tabs_.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
    case TITLE:
        return tab.title;
    case TIP:
        return tab.tip;
    case INITIALS:
        return tab.initials;
    case COLOR:
        return tab.color;
    case FADED:
        return tab.faded;
    default:
        return { };
    }
}

QHash<int, QByteArray> TabRows::roleNames() const
{
    return {
        { TITLE, "title" },
        { TIP, "tip" },
        { INITIALS, "initials" },
        { COLOR, "color" },
        { FADED, "faded" },
    };
}

void TabRows::append(const Tab& tab)
{
    auto row = static_cast<int>(tabs_.size());
    beginInsertRows({ }, row, row);
    tabs_.append(tab);
    endInsertRows();
}

void TabRows::remove(int index)
{
    beginRemoveRows({ }, index, index);
    tabs_.removeAt(index);
    endRemoveRows();
}

void TabRows::set(int index, const Tab& tab)
{
    tabs_[index] = tab;
    emit dataChanged(this->index(index), this->index(index));
}

void TabRows::move(int from, int to)
{
    // A row moving down goes before the row after its new place.
    beginMoveRows({ }, from, from, { }, to > from ? to + 1 : to);
    tabs_.move(from, to);
    endMoveRows();
}

TabStrip::TabStrip(QObject* parent)
    : QObject { parent }
    , rows_ { new TabRows { this } }
{
}

QAbstractItemModel* TabStrip::rows() const noexcept
{
    return rows_;
}

int TabStrip::count() const
{
    return rows_->rowCount();
}

QObject* TabStrip::data(int index) const
{
    return index >= 0 && index < count() ? rows_->tabs().at(index).data : nullptr;
}

QString TabStrip::title(int index) const
{
    return index >= 0 && index < count() ? rows_->tabs().at(index).title : QString { };
}

void TabStrip::add(QObject* data, const QString& title)
{
    bool was_closable = closable();
    rows_->append({ data, title, { }, { }, { }, false });

    if (current_ < 0) {
        current_ = 0;
        emit current_changed();
    }

    if (closable() != was_closable) {
        emit closable_changed();
    }
}

void TabStrip::remove(int index)
{
    if (index < 0 || index >= count()) {
        return;
    }

    bool was_closable = closable();
    rows_->remove(index);

    // The tab after the one closed takes its place, or the one before it at the end.
    if (index < current_ || current_ >= count()) {
        current_ = std::max(-1, current_ - 1);
    }

    emit current_changed();

    if (closable() != was_closable) {
        emit closable_changed();
    }
}

void TabStrip::set(int index, const QString& title, const QString& tip, const QString& initials, const QColor& color, bool faded)
{
    if (index >= 0 && index < count()) {
        rows_->set(index, { rows_->tabs().at(index).data, title, tip, initials, color, faded });
    }
}

void TabStrip::select(int index)
{
    if (index >= 0 && index < count() && index != current_) {
        select_quietly(index);
        emit selected(index);
    }
}

void TabStrip::select_quietly(int index)
{
    if (index != current_) {
        current_ = index;
        emit current_changed();
    }
}

bool TabStrip::closable() const
{
    return count() > 1;
}

void TabStrip::close(int index)
{
    emit close_requested(index);
}

void TabStrip::move(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= count() || to >= count()) {
        return;
    }

    rows_->move(from, to);

    if (current_ == from) {
        current_ = to;
    } else if (from < current_ && to >= current_) {
        --current_;
    } else if (from > current_ && to <= current_) {
        ++current_;
    }

    emit current_changed();
    emit moved();
}

void TabStrip::set_history(bool back, bool forward)
{
    if (back != can_go_back_ || forward != can_go_forward_) {
        can_go_back_ = back;
        can_go_forward_ = forward;
        emit history_changed();
    }
}

void TabStrip::set_pins_available(bool available)
{
    if (available != pins_available_) {
        pins_available_ = available;
        emit tools_changed();
    }
}

void TabStrip::set_members_shown(bool shown)
{
    if (shown != members_shown_) {
        members_shown_ = shown;
        emit tools_changed();
    }
}

void TabStrip::set_search_hint(const QString& hint)
{
    if (hint != search_hint_) {
        search_hint_ = hint;
        emit tools_changed();
    }
}

void TabStrip::set_search_text(const QString& text)
{
    if (text != search_text_) {
        search_text_ = text;
        emit search_text_changed();
    }
}

void TabStrip::set_pins_corner(QPointF corner)
{
    if (corner != pins_corner_) {
        pins_corner_ = corner;
        emit pins_corner_changed();
    }
}

void TabStrip::open_pins()
{
    emit pins_requested();
}

TabHeader::TabHeader(QWidget* parent)
    : QWidget { parent }
    , strip_ { new TabStrip { this } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    quick_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick_->setClearColor(theme_tokens().content);
    quick_->setInitialProperties({ { QStringLiteral("strip"), QVariant::fromValue(strip_) } });
    quick_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("TabHeader"));

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    auto* layout = new QHBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    setFixedHeight(quick_->initialSize().height());
    setMinimumWidth(quick_->initialSize().width());
}

TabHeader::~TabHeader()
{
    // The view lets go of the strip before it goes.
    delete quick_;
}

TabStrip* TabHeader::strip() const noexcept
{
    return strip_;
}

QPoint TabHeader::global(QPointF position) const
{
    return quick_->mapToGlobal(position.toPoint());
}

void TabHeader::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);

    if (event->type() == QEvent::PaletteChange) {
        quick_->setClearColor(theme_tokens().content);
    }
}

} // namespace binguschat::ui
