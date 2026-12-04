// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "client_page.hpp"

#include "avatar.hpp"
#include "bridge.hpp"
#include "composer.hpp"
#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "tab_strip.hpp"

#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>

#include <algorithm>

namespace binguschat::ui {

void ClientPage::new_tab()
{
    add_tab(origin_, { });
    tab_bar_->setCurrentIndex(tab_bar_->count() - 1);
    emit tabs_changed();
}

void ClientPage::open_in_new_tab(const QString& origin, const QString& channel_id)
{
    add_tab(origin, channel_id);
    tab_bar_->setCurrentIndex(tab_bar_->count() - 1);
    emit tabs_changed();
}

void ClientPage::close_current_tab()
{
    close_tab(tab_bar_->currentIndex());
}

QString ClientPage::saved_tabs() const
{
    QJsonArray tabs;

    for (int index = 0; index < tab_bar_->count(); ++index) {
        ChannelTab* tab = tab_at(index);
        tabs.append(QJsonArray { tab->origin(), tab->channel_id() });
    }

    QJsonObject saved { { QStringLiteral("tabs"), tabs }, { QStringLiteral("current"), tab_bar_->currentIndex() } };
    return QString::fromUtf8(QJsonDocument { saved }.toJson(QJsonDocument::Compact));
}

void ClientPage::restore_tabs(const QString& saved)
{
    QJsonObject object = QJsonDocument::fromJson(saved.toUtf8()).object();
    QJsonArray tabs = object.value(QStringLiteral("tabs")).toArray();

    if (tabs.isEmpty()) {
        return;
    }

    QSignalBlocker blocker { tab_bar_ };

    while (tab_bar_->count() > 0) {
        remove_tab(0);
    }

    for (const QJsonValue& value : tabs) {
        QJsonArray pair = value.toArray();
        add_tab(pair.at(0).toString(), pair.at(1).toString());
    }

    int current = std::clamp(object.value(QStringLiteral("current")).toInt(), 0, tab_bar_->count() - 1);
    select_tab(current);
    blocker.unblock();

    tab_bar_->setTabsClosable(tab_bar_->count() > 1);
    follow_tab();
}

ChannelTab* ClientPage::add_tab(const QString& origin, const QString& channel_id)
{
    auto* tab = new ChannelTab { bridge_, store_, open_channels_, *drafts_, *avatars_, tab_stack_ };
    tab->set_self_avatar(self_avatar_file_);
    tab->show_channel(origin, channel_id);

    connect(tab, &ChannelTab::title_changed, this, [this, tab] { update_tab(tab); });
    connect(tab, &ChannelTab::join_requested, this, &ClientPage::join_requested);
    connect(tab, &ChannelTab::status_message, this, &ClientPage::status_message);

    connect(tab, &ChannelTab::author_clicked, this, [this](const QString& guild_origin, const QString& member_id, QPoint global) {
        show_profile(guild_origin, member_id, global, false);
    });

    connect(tab, &ChannelTab::author_opened, this, &ClientPage::open_profile);

    connect(tab, &ChannelTab::pins_requested, this, [this, tab] {
        if (tab == current_tab()) {
            open_pins();
        }
    });

    connect(tab->composer(), &Composer::field_height_changed, this, [this, tab] { align_composer(*tab->composer()); });
    align_composer(*tab->composer());

    connect(tab, &ChannelTab::history_changed, this, [this, tab] {
        if (tab == current_tab()) {
            update_history();
        }
    });

    tab_stack_->addWidget(tab);

    QSignalBlocker blocker { tab_bar_ };
    int index = tab_bar_->addTab(tab->title());
    tab_bar_->setTabData(index, QVariant::fromValue(static_cast<QObject*>(tab)));
    tab_bar_->setTabsClosable(tab_bar_->count() > 1);
    update_tab(tab);

    return tab;
}

ChannelTab* ClientPage::tab_at(int index) const
{
    return qobject_cast<ChannelTab*>(tab_bar_->tabData(index).value<QObject*>());
}

void ClientPage::close_tab(int index)
{
    if (tab_bar_->count() <= 1 || index < 0 || index >= tab_bar_->count()) {
        return;
    }

    remove_tab(index);

    tab_bar_->setTabsClosable(tab_bar_->count() > 1);
    tab_selected(tab_bar_->currentIndex());
    emit tabs_changed();
}

void ClientPage::remove_tab(int index)
{
    ChannelTab* tab = tab_at(index);
    tab_bar_->removeTab(index);
    tab_stack_->removeWidget(tab);
    tab->hide();
    tab->deleteLater();
}

void ClientPage::select_tab(int index)
{
    tab_bar_->setCurrentIndex(index);
    tab_stack_->setCurrentWidget(tab_at(index));
}

void ClientPage::tab_selected(int index)
{
    ChannelTab* tab = tab_at(index);

    if (tab == nullptr) {
        return;
    }

    tab_stack_->setCurrentWidget(tab);
    composer_focus_wanted_ = true;
    follow_tab();
    emit tabs_changed();
}

void ClientPage::update_tab(ChannelTab* tab)
{
    for (int index = 0; index < tab_bar_->count(); ++index) {
        if (tab_at(index) == tab) {
            tab_bar_->setTabText(index, tab->title());
            tab_bar_->setTabToolTip(index, tab->full_title());
            update_tab_icon(index);
        }
    }

    if (tab == current_tab()) {
        emit title_changed(tab->full_title());
        take_focus();
    }
}

void ClientPage::focus_composer()
{
    composer_focus_wanted_ = true;
    take_focus();
}

void ClientPage::take_focus()
{
    QWidget* focus = QApplication::focusWidget();
    QWidget* editor = current_tab()->composer()->editor();

    if (!editor->isVisible() || !editor->isEnabled()) {
        return;
    }

    if (std::exchange(composer_focus_wanted_, false) || focus == nullptr || !focus->isVisible()) {
        editor->setFocus();
    }
}

void ClientPage::update_tab_icon(int index)
{
    tab_bar_->setTabIcon(index, guild_tab_icon(store_.find(tab_at(index)->origin()), devicePixelRatioF(), font()));
}

void ClientPage::follow_tab()
{
    ChannelTab* tab = current_tab();

    if (tab == nullptr) {
        return;
    }

    QString origin = tab->origin();
    channel_id_ = tab->channel_id();
    pick_first_channel_ = false;

    if (origin != origin_) {
        origin_ = origin;
        close_search();
        rail_->show_selected(origin_);

        if (origin_.isEmpty()) {
            view_timer_->stop();
        } else {
            bridge_.view_guild(origin_);
            view_timer_->start();
        }
    }

    store_.set_current(origin_, channel_id_);
    guild_changed(origin_);
    update_history();
    emit title_changed(tab->full_title());
    take_focus();

    if (!channel_id_.isEmpty()) {
        emit channel_shown(origin_, channel_id_);
    }
}

void ClientPage::go_back()
{
    if (current_tab()->can_go_back()) {
        current_tab()->go_back();
        follow_tab();
        emit tabs_changed();
    }
}

void ClientPage::go_forward()
{
    if (current_tab()->can_go_forward()) {
        current_tab()->go_forward();
        follow_tab();
        emit tabs_changed();
    }
}

void ClientPage::update_history()
{
    back_button_->setEnabled(current_tab()->can_go_back());
    forward_button_->setEnabled(current_tab()->can_go_forward());
    update_pins_button();
}

void ClientPage::align_composer(Composer& composer)
{
    composer.set_bottom_margin(std::max(4, account_bar_->sizeHint().height() - composer.field_height()));
}

} // namespace binguschat::ui
